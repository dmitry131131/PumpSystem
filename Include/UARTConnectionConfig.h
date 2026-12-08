#pragma once

#include <stdint.h>

// Device address reserved for the master on the UART link.
#define UART_MASTER_ADDRESS 0U
// Interval in milliseconds between Monitor presence checks.
#define UART_POLL_INTERVAL_MS 2000U

// Fixed UART frame size and offsets within its payload.
enum {
  UART_FRAME_LENGTH = 11,               // Three header bytes plus eight payload bytes.
  UART_PAYLOAD_CAPACITY = 8,            // Payload storage in bytes, including any padding.
  UART_TYPE_OFFSET = 0,                 // Data type or general command code.
  UART_OPERATION_OFFSET = 1,            // Operation code in an addressed pump request.
  UART_ROTATION_DIRECTION_OFFSET = 2,   // RotationDirection byte.
  UART_ROTATION_ANGLE_OFFSET = 3,       // Start of the little-endian float angle in degrees.
  UART_ROTATION_RPM_OFFSET = 7,         // Rotation speed in revolutions per minute.
  UART_ROTATION_LENGTH = 8,             // Meaningful payload bytes in a rotation request.
  UART_LEGACY_ROTATION = 0,             // Older rotation code still accepted by the master.
  UART_COMMAND_ERROR_TYPE_OFFSET = 1,   // CAN type of the failed request.
  UART_COMMAND_ERROR_RESULT_OFFSET = 2, // CanCommandResult explaining the failure.
  UART_COMMAND_ERROR_LENGTH = 3         // Meaningful payload bytes in a command error report.
};

// UART header category that determines how to interpret the first payload byte.
typedef enum { UART_GENERAL_COMMAND, UART_DATA } UartFrameType;

// General commands from Monitor intended for all pumps.
typedef enum { UART_GENERAL_START = 0x0, UART_GENERAL_STOP = 0x1 } GeneralCommandType;

// Types carried in the payload of UART_DATA frames.
typedef enum {
  UART_MASTER_REGISTRATION = 0x10, // Monitor probes a port for the master.
  UART_MASTER_RESPONSE = 0x11,     // Master replies to a registration probe.
  UART_REQUEST = 0x12,             // Monitor polls the master to check the active session.
  UART_RESPONSE = 0x13,            // Master replies to a session check.

  UART_DEVICE_ONLINE = 0x20,  // Master reports that a pump is present.
  UART_DEVICE_OFFLINE = 0x21, // Master reports that a pump is absent.

  UART_FORWARD_LOCK_REACHED = 0x30,  // Master reports an active forward limit.
  UART_FORWARD_LOCK_RELEASED = 0x31, // Master reports a released forward limit.
  UART_REVERSE_LOCK_REACHED = 0x32,  // Master reports an active reverse limit.
  UART_REVERSE_LOCK_RELEASED = 0x33, // Master reports a released reverse limit.

  UART_PUMP_OPERATION = 0x40,    // Monitor requests work for a specific pump.
  UART_CLEAR_DATA_BUFFER = 0x41, // Monitor asks the master to clear the addressed pump's queue.
  UART_START_EXECUTION = 0x42,   // Monitor starts the addressed pump.
  UART_CAN_COMMAND_ERROR = 0x43, // Payload carries the CAN type and result.
} UartDataType;

// Fixed 11-byte wire layout. Master and Monitor read and write it byte for byte.
typedef struct {
  uint8_t messageType;                 // Wire category from UartFrameType.
  uint8_t deviceId;                    // Addressed or reported device ID.
  uint8_t size;                        // Number of meaningful payload bytes.
  uint8_t data[UART_PAYLOAD_CAPACITY]; // Payload in wire order with unused padding.
} UartFrame;
