#include "CANRuntime.h"
#include "BusConnection.h"
#include "State.h"

// Timing and retry limits for CAN transmission and per-pump sessions.
enum {
  ATTENDANCE_PERIOD_MS = 1000,   // Interval between presence checks for a pump.
  FRAME_TX_TIMEOUT_MS = 50,     // Maximum time a frame may occupy the transmit mailbox.
  COMMAND_ACK_TIMEOUT_MS = 200, // Time to wait for an ACK or NACK before retrying.
  COMMAND_MAX_ATTEMPTS = 3      // Maximum transmissions of one command, including the first.
};

// HAL mailbox bit mask for the active CAN transmission, or zero when idle.
static uint32_t txMailbox;
// HAL tick in milliseconds when the active frame was submitted.
static uint32_t txStartedMs;
// Payload type of the active frame, used to preserve a stop already in progress.
static uint8_t txType;
// Requests cancellation of a pending transmission so a stop can take priority.
static bool abortTx;
// Registry index at which the round-robin transmit scan resumes.
static size_t nextPumpIndex;
// Pending registration decline. A zero DLC marks the slot empty.
static CanTxFrame registrationDecline;

// Marks a state change for the next notification to Monitor.
static void setPumpState(struct Pump *pump, enum PumpState state) {
  if (pump->state != state) {
    pump->state = state;
    pump->monitorNotified = 0;
  }
}

// Retains the first outstanding command error until Monitor can receive it.
static void reportPumpCommandError(struct Pump *pump, uint8_t type, enum CanCommandResult error) {
  if (pump->commandError == CAN_ACCEPTED) {
    pump->failedCommand = type;
    pump->commandError = error;
  }
}

// Discards the in-flight command and queue and requires a clear before resuming.
static void failCommands(struct Pump *pump, uint8_t type, enum CanCommandResult error) {
  reportPumpCommandError(pump, type, error);
  pump->inFlight.type = 0;
  pump->commandCount = 0;
  pump->requireClear = true;
}

// Queues an addressed command and records session or capacity failures for Monitor.
void queuePumpCommand(uint8_t pumpId, struct PumpCommand command) {
  struct Pump *pump = findPump(&pumps, pumpId);
  if (!pump) {
    return;
  }
  if (pump->state == PUMP_DISABLE || pump->needsNewSession) {
    reportPumpCommandError(pump, command.type, CAN_SESSION_LOST);
    return;
  }
  if (pump->requireClear && command.type != CLEAR_DATA_BUFFER) {
    return;
  }
  if (pump->commandCount == PUMP_COMMAND_CAPACITY) {
    reportPumpCommandError(pump, command.type, CAN_BUFFER_FULL);
    pump->commandCount = 0;
    pump->requireClear = true;
    return;
  }
  uint8_t tail = (pump->commandHead + pump->commandCount) % PUMP_COMMAND_CAPACITY;
  pump->commands[tail] = command;
  ++pump->commandCount;
  if (command.type == CLEAR_DATA_BUFFER) {
    pump->requireClear = false;
  }
}

// Preempts queued work with per-pump stop commands and aborts a competing CAN transmission.
void stopAllPumps(void) {
  for (size_t i = 0; i < pumps.size; ++i) {
    struct Pump *pump = &pumps.entries[i];
    pump->commandCount = 0;
    if (pump->inFlight.type != STOP_EXECUTION) {
      pump->inFlight.type = STOP_EXECUTION;
      pump->commandSeq = pump->nextSeq++;
      pump->attempts = 0;
    }
  }

  if (txMailbox && txType != STOP_EXECUTION) {
    abortTx = true;
  }
}

// Registers a pump or refreshes its session and queues the corresponding reply.
static void registerPump(uint8_t pumpId, uint32_t session, uint32_t now) {
  struct Pump *pump = findPump(&pumps, pumpId);
  if (!pump) {
    struct Pump newPump = {.id = pumpId, .state = PUMP_DISABLE};
    if (!addPump(&pumps, newPump)) {
      registrationDecline = createSessionFrame(pumpId, REGISTRATION_DECLINED, 0, session);
      return;
    }
    pump = findPump(&pumps, pumpId);
  }

  if (pump->session != session) {
    if (pump->inFlight.type || pump->commandCount) {
      uint8_t type =
          pump->inFlight.type ? pump->inFlight.type : pump->commands[pump->commandHead].type;
      failCommands(pump, type, CAN_SESSION_LOST);
    }
    pump->session = session;
    pump->nextSeq = 0;
    pump->attendanceSeq = 0;
    pump->awaitingAttendance = false;
    pump->needsNewSession = false;
    pump->requireClear = false;
    pump->lastAttendanceRequestMs = now - ATTENDANCE_PERIOD_MS;
    setPumpState(pump, PUMP_DISABLE);
  }
  pump->registrationReplyPending = true;
}

// Copies one received CAN frame while excluding the CAN RX callback.
static bool dequeueCanFrame(fifo_t rxQueue, CanRxFrame *frame) {
  uint32_t primask = __get_PRIMASK();
  __disable_irq();
  bool received = fifo_get(rxQueue, frame);
  __set_PRIMASK(primask);
  return received;
}

// Matches an ACK or NACK to the in-flight command and handles its result.
static void handleCommandReply(struct Pump *pump, uint8_t type, uint8_t seq, uint8_t value) {
  if (!pump->inFlight.type || pump->attempts == 0 || seq != pump->commandSeq) {
    return;
  }
  if (type == COMMAND_ACK && value == pump->inFlight.type) {
    pump->inFlight.type = 0;
  } else if (type == COMMAND_NACK && value >= CAN_INVALID_COMMAND && value <= CAN_BUFFER_EMPTY) {
    failCommands(pump, pump->inFlight.type, (enum CanCommandResult)value);
  }
}

// Accepts a presence-check reply only while waiting for that sequence and session.
static void handleAttendanceReply(struct Pump *pump, uint8_t seq, uint8_t value) {
  if (pump->awaitingAttendance && seq == pump->attendanceSeq && !pump->needsNewSession &&
      value <= PUMP_BLOCKED_REVERSE) {
    pump->awaitingAttendance = false;
    setPumpState(pump, (enum PumpState)value);
  }
}

// Updates limit state from an online pump's unsolicited notification.
static void handleLimitNotification(struct Pump *pump, uint8_t value) {
  if (pump->state != PUMP_DISABLE && value <= PUMP_BLOCKED_REVERSE) {
    setPumpState(pump, (enum PumpState)value);
  }
}

// Dispatches the validated reply or notification from a registered pump.
static void handlePumpReply(struct Pump *pump, uint8_t type, uint8_t seq, uint8_t value) {
  switch (type) {
  case COMMAND_ACK:
  case COMMAND_NACK:
    handleCommandReply(pump, type, seq, value);
    break;
  case ATTENDANCE_RESPONSE:
    handleAttendanceReply(pump, seq, value);
    break;
  case FORWARD_LOCK_REACHED:
  case REVERSE_LOCK_REACHED:
  case FORWARD_LOCK_RELEASED:
  case REVERSE_LOCK_RELEASED:
    handleLimitNotification(pump, value);
    break;
  default:
    break;
  }
}

// Validates one CAN frame and routes it to registration or pump reply handling.
static void receiveFrame(fifo_t rxQueue, uint32_t now) {
  CanRxFrame message;
  if (!dequeueCanFrame(rxQueue, &message)) {
    return;
  }

  uint16_t id = message.header.StdId;
  uint8_t length = message.header.DLC;
  uint8_t *data = message.data;
  uint8_t pumpId = id - CAN_PUMP_REPLY_BASE;
  if (!pumpId || !isCanFrameValid(id, length, data, 0)) {
    return;
  }

  if (data[CAN_TYPE_OFFSET] == REGISTRATION_REQUEST && length == CAN_REQUEST_LENGTH) {
    uint32_t session = readWireU32(&data[CAN_REQUEST_SESSION_OFFSET]);
    if (session) {
      registerPump(pumpId, session, now);
    }
    return;
  }
  if (length != CAN_REPLY_LENGTH) {
    return;
  }

  struct Pump *pump = findPump(&pumps, pumpId);
  if (!pump || readWireU32(&data[CAN_REPLY_SESSION_OFFSET]) != pump->session) {
    return;
  }

  handlePumpReply(pump, data[CAN_TYPE_OFFSET], data[CAN_SEQUENCE_OFFSET],
                  data[CAN_REPLY_VALUE_OFFSET]);
}

// Hands a CAN frame to the HAL and records the mailbox and send time on success.
static bool sendFrame(CAN_HandleTypeDef *can, CanTxFrame message, uint32_t now) {
  halError = HAL_CAN_AddTxMessage(can, &message.header, message.data, &txMailbox);
  if (halError != HAL_OK) {
    return false;
  }
  txStartedMs = now;
  txType = message.data[CAN_TYPE_OFFSET];
  return true;
}

// Tests whether a first attempt or retry is due for the current command.
static bool commandDue(const struct Pump *pump, uint32_t now) {
  return pump->attempts == 0 || now - pump->lastCommandSendMs >= COMMAND_ACK_TIMEOUT_MS;
}

// Expires unacknowledged commands and updates presence after missed replies.
static void checkTimeouts(uint32_t now) {
  for (size_t i = 0; i < pumps.size; ++i) {
    struct Pump *pump = &pumps.entries[i];
    if (pump->inFlight.type && pump->attempts == COMMAND_MAX_ATTEMPTS && commandDue(pump, now)) {
      failCommands(pump, pump->inFlight.type, CAN_COMMAND_TIMEOUT);
      pump->needsNewSession = true;
      pump->awaitingAttendance = false;
      setPumpState(pump, PUMP_DISABLE);
    }
    if (pump->awaitingAttendance && now - pump->lastAttendanceRequestMs >= ATTENDANCE_PERIOD_MS) {
      if (!pump->inFlight.type && pump->commandCount) {
        failCommands(pump, pump->commands[pump->commandHead].type, CAN_SESSION_LOST);
      } else {
        pump->commandCount = 0;
      }
      setPumpState(pump, PUMP_DISABLE);
    }
  }
}

// Encodes the in-flight command and updates retry state after submission.
static bool sendCommand(CAN_HandleTypeDef *can, struct Pump *pump, uint32_t now) {
  uint8_t type = pump->inFlight.type;
  CanTxFrame message = type == ROTATE || type == QUEUE_WAIT
                           ? createOperationFrame(pump->id, type, pump->commandSeq,
                                                  pump->inFlight.parameters, pump->session)
                           : createSessionFrame(pump->id, type, pump->commandSeq, pump->session);
  if (!sendFrame(can, message, now)) {
    return false;
  }
  pump->lastCommandSendMs = now;
  ++pump->attempts;
  return true;
}

// Moves the next queued command into the in-flight slot and assigns its sequence.
static void prepareNextCommand(struct Pump *pump) {
  if (pump->inFlight.type || !pump->commandCount || pump->state == PUMP_DISABLE) {
    return;
  }

  pump->inFlight = pump->commands[pump->commandHead];
  pump->commandHead = (pump->commandHead + 1) % PUMP_COMMAND_CAPACITY;
  --pump->commandCount;
  pump->commandSeq = pump->nextSeq++;
  pump->attempts = 0;
}

// Prioritizes registration and presence checks before pending pump commands.
static bool sendPumpFrame(CAN_HandleTypeDef *can, struct Pump *pump, uint32_t now) {
  if (pump->registrationReplyPending) {
    CanTxFrame reply = createSessionFrame(pump->id, REGISTRATION_SUCCESS, 0, pump->session);
    if (!sendFrame(can, reply, now)) {
      return false;
    }
    pump->registrationReplyPending = false;
    return true;
  }

  if (!pump->needsNewSession && now - pump->lastAttendanceRequestMs >= ATTENDANCE_PERIOD_MS) {
    uint8_t seq = pump->attendanceSeq + 1;
    CanTxFrame probe = createSessionFrame(pump->id, ATTENDANCE_REQUEST, seq, pump->session);
    if (!sendFrame(can, probe, now)) {
      return false;
    }
    pump->attendanceSeq = seq;
    pump->awaitingAttendance = true;
    pump->lastAttendanceRequestMs = now;
    return true;
  }
  prepareNextCommand(pump);

  return pump->inFlight.type && !pump->needsNewSession && commandDue(pump, now) &&
         sendCommand(can, pump, now);
}

// Serializes hardware TX so a stale retry cannot follow a newer command.
static bool canTxReady(CAN_HandleTypeDef *can, uint32_t now) {
  if (txMailbox && HAL_CAN_IsTxMessagePending(can, txMailbox)) {
    if (abortTx || now - txStartedMs >= FRAME_TX_TIMEOUT_MS) {
      HAL_CAN_AbortTxRequest(can, txMailbox);
    }
    return false;
  }
  txMailbox = 0;
  abortTx = false;
  return true;
}

// Sends the first due stop so ordinary traffic cannot delay a general stop.
static bool sendPendingStop(CAN_HandleTypeDef *can, uint32_t now) {
  for (size_t i = 0; i < pumps.size; ++i) {
    struct Pump *pump = &pumps.entries[i];
    if (pump->inFlight.type == STOP_EXECUTION && commandDue(pump, now) &&
        sendCommand(can, pump, now)) {
      return true;
    }
  }
  return false;
}

// Selects the next pump in round-robin order and gives it a transmission slot.
static bool sendNextPumpFrame(CAN_HandleTypeDef *can, uint32_t now) {
  for (size_t i = 0; i < pumps.size; ++i) {
    size_t index = (nextPumpIndex + i) % pumps.size;
    if (sendPumpFrame(can, &pumps.entries[index], now)) {
      nextPumpIndex = (index + 1) % pumps.size;
      return true;
    }
  }
  return false;
}

// Services reception and timeouts before scheduling the next CAN transmission.
void serviceCan(CAN_HandleTypeDef *can, fifo_t rxQueue) {
  uint32_t now = HAL_GetTick();
  receiveFrame(rxQueue, now);
  checkTimeouts(now);

  if (!canTxReady(can, now) || sendPendingStop(can, now) || sendNextPumpFrame(can, now)) {
    return;
  }
  if (registrationDecline.header.DLC && sendFrame(can, registrationDecline, now)) {
    registrationDecline.header.DLC = 0;
  }
}
