#include "UARTRuntime.h"

#include <math.h>
#include <string.h>

#include "CANProtocol.h"
#include "CANRuntime.h"
#include "State.h"
#include "UART.h"

// Inactivity in milliseconds before the master expires its Monitor session.
#define MONITOR_TIMEOUT_MS (3U * UART_POLL_INTERVAL_MS)

// HAL tick in milliseconds of the last registration or acknowledged Monitor poll.
static uint32_t lastMonitorRequestMs;

// Ends an inactive session and discards queued replies while any active TX finishes.
static void expireMonitorSession(fifo_t txQueue) {
  if (!registeredByMonitor || HAL_GetTick() - lastMonitorRequestMs < MONITOR_TIMEOUT_MS) {
    return;
  }

  registeredByMonitor = 0;
  while (!fifo_is_empty(txQueue)) {
    fifo_discard(txQueue, 1, E_FIFO_FRONT);
  }
}

// Selects the Monitor data type for a recognized pump state.
static bool pumpStatusType(enum PumpState state, UartDataType *type) {
  switch (state) {
  case PUMP_ENABLE:
    *type = UART_DEVICE_ONLINE;
    return true;
  case PUMP_DISABLE:
    *type = UART_DEVICE_OFFLINE;
    return true;
  case PUMP_BLOCKED_FORWARD:
    *type = UART_FORWARD_LOCK_REACHED;
    return true;
  case PUMP_BLOCKED_REVERSE:
    *type = UART_REVERSE_LOCK_REACHED;
    return true;
  default:
    return false;
  }
}

// Enqueues the pending pump command error for Monitor, clearing it after success.
static bool queuePumpError(struct Pump *pump, fifo_t txQueue) {
  if (pump->commandError == CAN_ACCEPTED) {
    return true;
  }

  UartFrame frame = {
      .messageType = UART_DATA,
      .deviceId = pump->id,
      .size = UART_COMMAND_ERROR_LENGTH,
      .data =
          {
              [UART_TYPE_OFFSET] = UART_CAN_COMMAND_ERROR,
              [UART_COMMAND_ERROR_TYPE_OFFSET] = pump->failedCommand,
              [UART_COMMAND_ERROR_RESULT_OFFSET] = pump->commandError,
          },
  };
  if (!fifo_add(txQueue, &frame)) {
    return false;
  }
  pump->commandError = CAN_ACCEPTED;
  return true;
}

// Enqueues a changed pump state and leaves it pending if the UART queue is full.
static bool queuePumpStatus(struct Pump *pump, fifo_t txQueue) {
  UartDataType type;
  if (pump->monitorNotified || !pumpStatusType(pump->state, &type)) {
    return true;
  }

  UartFrame frame = createUartDataFrame(pump->id, type);
  if (!fifo_add(txQueue, &frame)) {
    return false;
  }
  pump->monitorNotified = 1;
  return true;
}

// Queues pump errors and status changes in registry order for the active Monitor.
static void queuePumpNotifications(fifo_t txQueue) {
  if (!registeredByMonitor) {
    return;
  }
  for (size_t i = 0; i < pumps.size; ++i) {
    struct Pump *pump = &pumps.entries[i];
    if (!queuePumpError(pump, txQueue) || !queuePumpStatus(pump, txQueue)) {
      break;
    }
  }
}

// Starts the Monitor session and schedules a fresh status report for every pump.
static void registerMonitor(fifo_t txQueue) {
  UartFrame reply = createUartDataFrame(UART_MASTER_ADDRESS, UART_MASTER_RESPONSE);
  fifo_add(txQueue, &reply);
  registeredByMonitor = 1;
  lastMonitorRequestMs = HAL_GetTick();
  for (size_t i = 0; i < pumps.size; ++i) {
    pumps.entries[i].monitorNotified = 0;
  }
}

// Replies to a valid Monitor poll and refreshes the session if the reply is queued.
static void replyToMonitorPoll(const UartFrame *frame, fifo_t txQueue) {
  if (!registeredByMonitor || frame->deviceId != UART_MASTER_ADDRESS || frame->size != 1) {
    return;
  }

  UartFrame reply = createUartDataFrame(UART_MASTER_ADDRESS, UART_RESPONSE);
  if (fifo_add(txQueue, &reply)) {
    lastMonitorRequestMs = HAL_GetTick();
  }
}

// Validates a UART rotation and queues its CAN operation parameters for the target pump.
static void queueRotation(const UartFrame *frame) {
  if (frame->size != UART_ROTATION_LENGTH) {
    return;
  }

  const uint8_t direction = frame->data[UART_ROTATION_DIRECTION_OFFSET];
  const uint8_t rpm = frame->data[UART_ROTATION_RPM_OFFSET];
  if ((direction != FORWARD && direction != REVERSE) || rpm < PUMP_MIN_RPM || rpm > PUMP_MAX_RPM) {
    return;
  }

  float angleDegrees;
  memcpy(&angleDegrees, &frame->data[UART_ROTATION_ANGLE_OFFSET], sizeof(angleDegrees));
  if (!isfinite(angleDegrees) || angleDegrees < 0.0f) {
    return;
  }

  struct PumpCommand command = {.type = ROTATE};
  uint32_t angleBits;
  memcpy(&angleBits, &angleDegrees, sizeof(angleBits));
  writeWireU32(command.parameters, angleBits);
  command.parameters[CAN_ROTATION_FLAGS_OFFSET - CAN_PARAMETERS_OFFSET] =
      (rpm << CAN_ROTATION_RPM_SHIFT) | direction;
  queuePumpCommand(frame->deviceId, command);
}

// Dispatches an addressed UART operation after validating its common payload.
static void handlePumpOperation(const UartFrame *frame) {
  if (!registeredByMonitor || frame->size <= UART_OPERATION_OFFSET ||
      frame->size > sizeof(frame->data)) {
    return;
  }

  switch (frame->data[UART_OPERATION_OFFSET]) {
  case UART_LEGACY_ROTATION:
  case ROTATION:
    queueRotation(frame);
    break;
  case WAITING:
    // TODO: Define the UART payload for the waiting operation.
    break;
  default:
    break;
  }
}

// Queues a start request for the pump addressed by a one-byte UART data frame.
static void startAddressedPump(const UartFrame *frame) {
  if (registeredByMonitor && frame->size == 1) {
    queuePumpCommand(frame->deviceId, (struct PumpCommand){.type = START_EXECUTION});
  }
}

// Queues a clear request for the pump addressed by the Monitor.
static void clearAddressedPump(const UartFrame *frame) {
  if (registeredByMonitor) {
    queuePumpCommand(frame->deviceId, (struct PumpCommand){.type = CLEAR_DATA_BUFFER});
  }
}

// Routes UART data from Monitor by the first payload byte.
static void handleMonitorData(const UartFrame *frame, fifo_t txQueue) {
  if (frame->size <= UART_TYPE_OFFSET) {
    return;
  }

  switch (frame->data[UART_TYPE_OFFSET]) {
  case UART_MASTER_REGISTRATION:
    registerMonitor(txQueue);
    break;
  case UART_REQUEST:
    replyToMonitorPoll(frame, txQueue);
    break;
  case UART_PUMP_OPERATION:
    handlePumpOperation(frame);
    break;
  case UART_START_EXECUTION:
    startAddressedPump(frame);
    break;
  case UART_CLEAR_DATA_BUFFER:
    clearAddressedPump(frame);
    break;
  default:
    break;
  }
}

// Distributes a general start request by queuing a command for each online pump.
static void startAllPumps(void) {
  for (size_t i = 0; i < pumps.size; ++i) {
    struct Pump *pump = &pumps.entries[i];
    if (pump->state != PUMP_DISABLE) {
      queuePumpCommand(pump->id, (struct PumpCommand){.type = START_EXECUTION});
    }
  }
}

// Dispatches general commands from a registered Monitor.
static void handleGeneralCommand(const UartFrame *frame) {
  if (!registeredByMonitor || frame->size <= UART_TYPE_OFFSET) {
    return;
  }

  switch (frame->data[UART_TYPE_OFFSET]) {
  case UART_GENERAL_START:
    startAllPumps();
    break;
  case UART_GENERAL_STOP:
    stopAllPumps();
    break;
  default:
    break;
  }
}

// Copies the next Monitor frame while excluding the RX callback.
static bool peekMonitorFrame(fifo_t rxQueue, UartFrame *frame) {
  uint32_t primask = __get_PRIMASK();
  __disable_irq();
  bool received = fifo_peek(rxQueue, frame);
  __set_PRIMASK(primask);
  return received;
}

// Removes the previously peeked head frame. The RX callback only appends.
static bool removeMonitorFrame(fifo_t rxQueue) {
  uint32_t primask = __get_PRIMASK();
  __disable_irq();
  bool removed = fifo_discard(rxQueue, 1, E_FIFO_FRONT);
  __set_PRIMASK(primask);
  return removed;
}

// Identifies requests that must wait until a UART reply can be queued.
static bool needsMonitorReply(const UartFrame *frame) {
  return frame->messageType == UART_DATA && frame->size > UART_TYPE_OFFSET &&
         (frame->data[UART_TYPE_OFFSET] == UART_MASTER_REGISTRATION ||
          frame->data[UART_TYPE_OFFSET] == UART_REQUEST);
}

// Consumes one Monitor frame when the queues allow it and routes by category.
static void receiveMonitorFrame(fifo_t rxQueue, fifo_t txQueue) {
  UartFrame frame;
  if (!peekMonitorFrame(rxQueue, &frame) || (needsMonitorReply(&frame) && fifo_is_full(txQueue)) ||
      !removeMonitorFrame(rxQueue)) {
    return;
  }

  switch ((UartFrameType)frame.messageType) {
  case UART_DATA:
    handleMonitorData(&frame, txQueue);
    break;
  case UART_GENERAL_COMMAND:
    handleGeneralCommand(&frame);
    break;
  default:
    break;
  }
}

// Starts one interrupt-driven write and retains the frame until the HAL finishes.
static void sendMonitorFrame(UART_HandleTypeDef *uart, fifo_t txQueue) {
  if (!registeredByMonitor || uart->gState != HAL_UART_STATE_READY) {
    return;
  }
  if (fifo_get(txQueue, &uartTxFrame)) {
    HAL_UART_Transmit_IT(uart, (uint8_t *)&uartTxFrame, sizeof(UartFrame));
  }
}

// Maintains the Monitor session and advances each UART queue once per pass.
void serviceUart(UART_HandleTypeDef *uart, fifo_t rxQueue, fifo_t txQueue) {
  expireMonitorSession(txQueue);
  receiveMonitorFrame(rxQueue, txQueue);
  sendMonitorFrame(uart, txQueue);
  queuePumpNotifications(txQueue);
}
