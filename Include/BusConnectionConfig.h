#ifndef BUS_CONNECTION_H
#define BUS_CONNECTION_H

// Message codes in the CAN frame payload shared by master and pump.
enum CanMessageType {
  REGISTRATION_REQUEST = 0x10,
  REGISTRATION_SUCCESS = 0x11,
  REGISTRATION_DECLINED = 0x12,

  FORWARD_LOCK_REACHED = 0x13,
  FORWARD_LOCK_RELEASED = 0x14,
  REVERSE_LOCK_REACHED = 0x15,
  REVERSE_LOCK_RELEASED = 0x16,

  ROTATE = 0x20,
  CLEAR_DATA_BUFFER = 0x21,
  START_EXECUTION = 0x22,
  STOP_EXECUTION = 0x23,
  QUEUE_WAIT = 0x24,

  ATTENDANCE_REQUEST = 0x30,
  ATTENDANCE_RESPONSE = 0x31,
  COMMAND_ACK = 0x32,
  COMMAND_NACK = 0x33
};

// Motor directions as encoded in CAN and UART payloads.
enum RotationDirection { REVERSE = 0, FORWARD = 1 };

// Pump availability and active motor limit.
enum PumpState {
  PUMP_ENABLE = 0,
  PUMP_BLOCKED_FORWARD = 1,
  PUMP_BLOCKED_REVERSE = 2,
  PUMP_DISABLE = 3 // Offline state tracked by the master.
};

// Selects the parameters of a queued pump operation.
enum OperationCode { ROTATION = 0x01, WAITING = 0x02 };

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
