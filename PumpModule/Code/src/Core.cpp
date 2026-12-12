#include <Arduino.h>
#include <avr/eeprom.h>
#include <math.h>
#include <string.h>

#include "BusConnection.hpp"
#include "Config.hpp"
#include "FloatConverter.hpp"
#include "OperationBuffer.hpp"
#include "PinChangeInterrupt.h"
#include "Rotation.hpp"

namespace {

// Whether the pump should take the next operation from its queue.
enum class ExecutionState { WAIT_FOR_COMMAND, EXECUTE };

// Microsteps per full motor step selected at startup.
constexpr unsigned INITIAL_MICROSTEP_MULTIPLIER = 16;
// Settling time in milliseconds before the first limit switch sample.
constexpr unsigned long HARDWARE_STARTUP_MS = 2000;
// Time in milliseconds to let the limit switch contacts settle after an interrupt.
constexpr unsigned long LIMIT_SWITCH_DEBOUNCE_MS = 50;
// First step count that cannot fit in the AVR 16-bit unsigned counter.
constexpr float MAX_STEP_COUNT_EXCLUSIVE = 65536.0f;
// Half of the 8-bit sequence space, used to identify a stop ahead of the expected sequence.
constexpr uint8_t SEQUENCE_HALF_RANGE = 128;

// CAN connection and per-session command history.
// MCP2515 driver instance for the pump CAN interface.
MCP2515 canController(CS_PIN);
// True once the MCP2515 is configured and accepting addressed frames.
bool controllerReady;
// True once the master has accepted the current CAN session.
bool registeredWithMaster;
// EEPROM counter that supplies the high 16 bits of the first session token after boot.
uint16_t EEMEM bootCounter;
// Current CAN session token, advanced on loss of master attendance.
uint32_t session;
// Millis tick when the most recent registration request was queued.
unsigned long lastRegistrationMs;
// Millis tick of registration acceptance or the last valid master presence check.
unsigned long lastAttendanceMs;
// Next expected command sequence for the current CAN session.
uint8_t nextSeq;
// Most recently applied command frame, cached for duplicate detection. Zero DLC marks it empty.
can_frame lastCommand;
// Result for the cached command, replayed when its ACK or NACK was lost.
CanCommandResult lastResult;

// Limit switches and pending state notification.
// Latest debounced limit state reported by the pump.
PumpState pumpState = PUMP_ENABLE;
// Set by the limit interrupt and cleared by the main loop before debouncing.
volatile bool limitSwitchChanged = false;
// True while a limit notification still needs a slot in the CAN TX queue.
bool limitNotificationPending = false;
// Payload type for the pending limit transition.
CanMessageType limitNotification;

// Operation execution and the non-blocking wait timer.
// Controls whether the main loop dispatches queued pump operations.
ExecutionState executionState = ExecutionState::WAIT_FOR_COMMAND;
// FIFO of pump operations waiting to execute.
OperationBuffer operations;
// True after timing the current wait operation has started.
bool waitingActive = false;
// Millis tick when the current wait operation started.
unsigned long waitStartedMs = 0;
// Duration in milliseconds of the current wait operation.
unsigned long waitDurationMs = 0;

// Stops the driver immediately and leaves debouncing to the main loop.
void onLimitSwitchInterrupt() {
  limitSwitchChanged = true;
  digitalWrite(ENABLE_PIN, HIGH);
}

// Reads the active-low limits, giving the reverse limit precedence.
PumpState readPumpState() {
  if (digitalRead(REVERSE_SWITCH_PIN) == LOW) {
    return PUMP_BLOCKED_REVERSE;
  }
  if (digitalRead(FORWARD_SWITCH_PIN) == LOW) {
    return PUMP_BLOCKED_FORWARD;
  }
  return PUMP_ENABLE;
}

// Configures the motor driver, LEDs, and limit-switch interrupts.
void initPumpPins() {
  pinMode(DIR_PIN, OUTPUT);
  pinMode(STEP_PIN, OUTPUT);
  pinMode(MS1_PIN, OUTPUT);
  pinMode(MS2_PIN, OUTPUT);
  pinMode(MS3_PIN, OUTPUT);
  pinMode(ENABLE_PIN, OUTPUT);

  pinMode(GREEN_INDICATOR_PIN, OUTPUT);
  digitalWrite(GREEN_INDICATOR_PIN, LOW);
  pinMode(RED_INDICATOR_PIN, OUTPUT);
  digitalWrite(RED_INDICATOR_PIN, LOW);

  pinMode(FORWARD_SWITCH_PIN, INPUT_PULLUP);
  attachPCINT(digitalPinToPCINT(FORWARD_SWITCH_PIN), onLimitSwitchInterrupt, CHANGE);
  pinMode(REVERSE_SWITCH_PIN, INPUT_PULLUP);
  attachPCINT(digitalPinToPCINT(REVERSE_SWITCH_PIN), onLimitSwitchInterrupt, CHANGE);

  digitalWrite(ENABLE_PIN, HIGH);
  setMicrostepMultiplier(INITIAL_MICROSTEP_MULTIPLIER);
}

// Creates the first session for this boot and makes its registration immediately due.
void initCanSession() {
  // The upper word changes at boot. The lower word changes when a session expires.
  const uint16_t boot = eeprom_read_word(&bootCounter) + 1U;
  eeprom_update_word(&bootCounter, boot);
  session = (static_cast<uint32_t>(boot) << 16) | 1U;
  lastRegistrationMs = millis() - REGISTRATION_RETRY_MS;
}

// Pauses execution, keeping queued operations available for a future start.
void pauseExecution() {
  executionState = ExecutionState::WAIT_FOR_COMMAND;
  waitingActive = false;
}

// Disables the driver and pauses the current rotation or wait.
CanCommandResult stopExecution() {
  digitalWrite(ENABLE_PIN, HIGH);
  pauseExecution();
  return CAN_ACCEPTED;
}

// Starts queued work if there is at least one operation.
CanCommandResult startExecution() {
  if (operations.isEmpty()) {
    return CAN_BUFFER_EMPTY;
  }
  executionState = ExecutionState::EXECUTE;
  return CAN_ACCEPTED;
}

// Discards the queued operations and cancels the current wait.
CanCommandResult clearOperationQueue() {
  operations.clear();
  pauseExecution();
  return CAN_ACCEPTED;
}

// Queues an operation and waits for a start command before executing it.
CanCommandResult queueOperation(const PumpOperation &operation) {
  if (!operations.push(operation)) {
    return CAN_BUFFER_FULL;
  }
  executionState = ExecutionState::WAIT_FOR_COMMAND;
  return CAN_ACCEPTED;
}

// Checks the rotation parameters against the motor speed and AVR step-counter limits.
bool isRotationValid(float angleDegrees, uint8_t rpm) {
  const float steps = angleDegrees * STEPS_PER_REV * microstepMultiplier() / 360;
  return isfinite(angleDegrees) && angleDegrees >= 0 && steps < MAX_STEP_COUNT_EXCLUSIVE &&
         rpm >= PUMP_MIN_RPM && rpm <= PUMP_MAX_RPM;
}

// Decodes the rotation payload and queues it if the motor can execute it.
CanCommandResult queueRotation(const can_frame &frame) {
  const float angleDegrees = FloatConverter::bytesToFloat(&frame.data[CAN_PARAMETERS_OFFSET]);
  const uint8_t flags = frame.data[CAN_ROTATION_FLAGS_OFFSET];
  const uint8_t rpm = flags >> CAN_ROTATION_RPM_SHIFT;
  if (!isRotationValid(angleDegrees, rpm)) {
    return CAN_INVALID_COMMAND;
  }

  PumpOperation operation = {};
  operation.code = ROTATION;
  operation.params.rotation = {static_cast<RotationDirection>(flags & CAN_ROTATION_DIRECTION_MASK),
                               angleDegrees, rpm};
  return queueOperation(operation);
}

// Decodes the duration of a wait operation and queues it.
CanCommandResult queueWait(const can_frame &frame) {
  PumpOperation operation = {};
  operation.code = WAITING;
  operation.params.waiting.durationMs = readWireU32(&frame.data[CAN_PARAMETERS_OFFSET]);
  return queueOperation(operation);
}

// Routes a validated addressed command to its operation or execution handler.
CanCommandResult applyCommand(const can_frame &frame) {
  switch (frame.data[CAN_TYPE_OFFSET]) {
  case STOP_EXECUTION:
    return stopExecution();
  case START_EXECUTION:
    return startExecution();
  case CLEAR_DATA_BUFFER:
    return clearOperationQueue();
  case ROTATE:
    return queueRotation(frame);
  case QUEUE_WAIT:
    return queueWait(frame);
  default:
    return CAN_INVALID_COMMAND;
  }
}

// Checks the address, wire length, CRC, and session of a master-originated frame.
bool acceptsFrame(const can_frame &frame) {
  if (frame.can_id != PUMP_CAN_ID || frame.can_dlc < CAN_MIN_PAYLOAD_LENGTH ||
      frame.can_dlc > CAN_MAX_PAYLOAD_LENGTH) {
    return false;
  }
  const uint8_t type = frame.data[CAN_TYPE_OFFSET];
  const bool carriesOperation = type == ROTATE || type == QUEUE_WAIT;
  const uint8_t length = carriesOperation ? canOperationLength(type) : CAN_REQUEST_LENGTH;
  return frame.can_dlc == length &&
         isCanFrameValid(PUMP_CAN_ID, length, frame.data, carriesOperation ? session : 0) &&
         (carriesOperation || readWireU32(&frame.data[CAN_REQUEST_SESSION_OFFSET]) == session);
}

// Applies a new command once and replays the cached reply for exact duplicates.
// Returns false when a new stop command should interrupt an active rotation.
bool handlePumpCommand(const can_frame &frame) {
  const uint8_t type = frame.data[CAN_TYPE_OFFSET];
  const uint8_t seq = frame.data[CAN_SEQUENCE_OFFSET];
  // A stop may skip a sequence the master cancelled while waiting for its ACK.
  const uint8_t ahead = seq - nextSeq;
  const bool isNew = ahead == 0 || (type == STOP_EXECUTION && ahead < SEQUENCE_HALF_RANGE);
  if (isNew) {
    lastResult = applyCommand(frame);
    lastCommand = frame;
    nextSeq = seq + 1;
  } else if (frame.can_dlc != lastCommand.can_dlc ||
             memcmp(frame.data, lastCommand.data, frame.can_dlc) != 0) {
    return true;
  }

  const bool accepted = lastResult == CAN_ACCEPTED;
  queueCanReply(accepted ? COMMAND_ACK : COMMAND_NACK, seq,
                accepted ? type : static_cast<uint8_t>(lastResult), session);
  return !isNew || type != STOP_EXECUTION;
}

// Routes valid frames for the current session and reports whether motion may continue.
bool handleFrame(const can_frame &frame, unsigned long nowMs) {
  if (!acceptsFrame(frame)) {
    return true;
  }

  const uint8_t type = frame.data[CAN_TYPE_OFFSET];
  if (type == REGISTRATION_SUCCESS && !registeredWithMaster) {
    registeredWithMaster = true;
    lastAttendanceMs = nowMs;
    digitalWrite(GREEN_INDICATOR_PIN, HIGH);
  }
  if (!registeredWithMaster || type == REGISTRATION_SUCCESS || type == REGISTRATION_DECLINED) {
    return true;
  }
  if (type == ATTENDANCE_REQUEST) {
    lastAttendanceMs = nowMs;
    queueCanReply(ATTENDANCE_RESPONSE, frame.data[CAN_SEQUENCE_OFFSET], pumpState, session);
    return true;
  }
  return handlePumpCommand(frame);
}

// Expires a lost master session, resets command history, and makes registration due again.
void expireCanSession(unsigned long nowMs) {
  if (!registeredWithMaster || nowMs - lastAttendanceMs < MASTER_ATTENDANCE_TIMEOUT_MS) {
    return;
  }

  registeredWithMaster = false;
  digitalWrite(GREEN_INDICATOR_PIN, LOW);
  ++session;
  if (static_cast<uint16_t>(session) == 0) {
    eeprom_update_word(&bootCounter, static_cast<uint16_t>(session >> 16));
    ++session;
  }
  nextSeq = 0;
  lastCommand.can_dlc = 0;
  clearOperationQueue();
  lastRegistrationMs = nowMs - REGISTRATION_RETRY_MS;
}

// Advances CAN traffic and returns false when the motor should stop the current rotation.
bool serviceCan() {
  serviceCanTx(canController);
  if (limitSwitchChanged) {
    return false;
  }

  const auto nowMs = millis();
  expireCanSession(nowMs);
  if (!registeredWithMaster && nowMs - lastRegistrationMs >= REGISTRATION_RETRY_MS &&
      queueCanRegistration(session)) {
    lastRegistrationMs = nowMs;
  }

  can_frame frame;
  return (!dequeueCanFrame(frame) || handleFrame(frame, nowMs)) && !limitSwitchChanged;
}

// Selects the notification corresponding to an observed limit transition.
CanMessageType limitTransition(PumpState previous, PumpState current) {
  switch (current) {
  case PUMP_BLOCKED_FORWARD:
    return FORWARD_LOCK_REACHED;
  case PUMP_BLOCKED_REVERSE:
    return REVERSE_LOCK_REACHED;
  default:
    return previous == PUMP_BLOCKED_FORWARD ? FORWARD_LOCK_RELEASED : REVERSE_LOCK_RELEASED;
  }
}

// Debounces a limit interrupt and reports any change to the master.
void serviceLimitSwitches() {
  if (limitSwitchChanged) {
    limitSwitchChanged = false;
    pauseExecution();
    delay(LIMIT_SWITCH_DEBOUNCE_MS);

    const PumpState newState = readPumpState();
    if (newState != pumpState) {
      limitNotification = limitTransition(pumpState, newState);
      pumpState = newState;
      operations.clear();
      limitNotificationPending = true;
    }
  }

  if (registeredWithMaster && limitNotificationPending &&
      queueCanReply(limitNotification, 0, pumpState, session)) {
    limitNotificationPending = false;
  }
}

// Runs the rotation unless its direction is blocked by the corresponding limit.
void executeRotation(RotationParams rotation) {
  if ((pumpState == PUMP_BLOCKED_FORWARD && rotation.direction == FORWARD) ||
      (pumpState == PUMP_BLOCKED_REVERSE && rotation.direction == REVERSE)) {
    executionState = ExecutionState::WAIT_FOR_COMMAND;
    return;
  }

  // The copied parameters remain valid even if CAN processing changes the queue.
  operations.pop();
  digitalWrite(RED_INDICATOR_PIN, HIGH);
  rotate(rotation.direction, rotation.angleDegrees, rotation.rpm, serviceCan);
  digitalWrite(RED_INDICATOR_PIN, LOW);
}

// Starts or completes a non-blocking wait so the main loop can keep serving CAN.
void executeWait(const WaitingParams &wait) {
  if (!waitingActive) {
    waitingActive = true;
    waitStartedMs = millis();
    waitDurationMs = wait.durationMs;
    return;
  }

  if (millis() - waitStartedMs >= waitDurationMs) {
    waitingActive = false;
    operations.pop();
  }
}

// Dispatches the next operation while execution is active.
void serviceOperations() {
  if (executionState != ExecutionState::EXECUTE) {
    return;
  }

  const PumpOperation *operation = operations.peek();
  if (!operation) {
    executionState = ExecutionState::WAIT_FOR_COMMAND;
    return;
  }

  switch (operation->code) {
  case ROTATION:
    executeRotation(operation->params.rotation);
    break;
  case WAITING:
    executeWait(operation->params.waiting);
    break;
  default:
    operations.pop();
    break;
  }
}
} // namespace

// Initializes hardware, samples the initial limit state, and creates a CAN session.
void setup() {
  initPumpPins();
  delay(HARDWARE_STARTUP_MS);
  pumpState = readPumpState();
  initCanSession();
}

// Brings CAN online and serves the limit switches, CAN traffic, and operation queue.
void loop() {
  if (!controllerReady) {
    controllerReady = initCan(canController) == MCP2515::ERROR_OK;
    if (!controllerReady) {
      delay(REGISTRATION_RETRY_MS);
      return;
    }
  }

  serviceLimitSwitches();
  serviceCan();
  serviceOperations();
}
