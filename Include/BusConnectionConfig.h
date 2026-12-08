#ifndef BUS_CONNECTION_H
#define BUS_CONNECTION_H

// Message codes in the CAN frame payload shared by master and pump.
enum CanMessageType {
  REGISTRATION_REQUEST = 0x10,  // Pump asks the master to register its session.
  REGISTRATION_SUCCESS = 0x11,  // Master accepts the session.
  REGISTRATION_DECLINED = 0x12, // Master declines the session when its registry is full.

  FORWARD_LOCK_REACHED = 0x13,  // Pump reports that the forward limit is active.
  FORWARD_LOCK_RELEASED = 0x14, // Pump reports that the forward limit was released.
  REVERSE_LOCK_REACHED = 0x15,  // Pump reports that the reverse limit is active.
  REVERSE_LOCK_RELEASED = 0x16, // Pump reports that the reverse limit was released.

  ROTATE = 0x20,            // Queues a rotation using an 8-byte pump command.
  CLEAR_DATA_BUFFER = 0x21, // Clears the pump operation queue.
  START_EXECUTION = 0x22,   // Starts executing queued pump operations.
  STOP_EXECUTION = 0x23,    // Pauses execution and disables the motor driver.
  QUEUE_WAIT = 0x24,        // Queues a timed pause using a 7-byte CAN frame.

  ATTENDANCE_REQUEST = 0x30,  // Master polls a registered pump.
  ATTENDANCE_RESPONSE = 0x31, // Pump replies with its current state.
  COMMAND_ACK = 0x32,         // Pump accepted the request and echoes the type.
  COMMAND_NACK = 0x33         // Pump rejected the request and returns a result code.
};

// Motor directions as encoded in CAN and UART payloads.
enum RotationDirection { REVERSE = 0, FORWARD = 1 };

// Pump availability and active motor limit.
enum PumpState {
  PUMP_ENABLE = 0,          // Online with neither limit active.
  PUMP_BLOCKED_FORWARD = 1, // Online with forward travel blocked.
  PUMP_BLOCKED_REVERSE = 2, // Online with reverse travel blocked.
  PUMP_DISABLE = 3          // Offline state tracked by the master.
};

// Selects the parameters of a queued pump operation.
enum OperationCode { ROTATION = 0x01, WAITING = 0x02 };

// Inclusive motor speed bounds in revolutions per minute.
enum { PUMP_MIN_RPM = 2, PUMP_MAX_RPM = 16 };

// Parameters of one motor rotation.
struct RotationParams {
  enum RotationDirection direction; // Requested direction of travel.
  float angleDegrees;               // Requested nonnegative angle in degrees.
  unsigned rpm;                     // Motor speed in RPM, from 2 through 16.
};

// Parameters of one timed pause.
struct WaitingParams {
  unsigned long durationMs; // Duration of the pause in milliseconds.
};

// Work item stored in the pump operation queue.
struct PumpOperation {
  enum OperationCode code; // Selects the active member of params.

  // Parameters for the selected operation.
  union {
    struct RotationParams rotation; // Used when code is ROTATION.
    struct WaitingParams waiting;   // Used when code is WAITING.
  } params;                         // Parameters interpreted according to code.
};

#endif
