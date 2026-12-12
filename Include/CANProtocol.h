#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "BusConnectionConfig.h"

// CAN addressing, payload offsets, and wire sizes shared by master and pump.
enum {
  CAN_PUMP_REPLY_BASE = 0x100, // Added to the pump address for pump-originated frames.
  CAN_MIN_PAYLOAD_LENGTH = 3,  // Minimum envelope size for type, sequence, and CRC.
  CAN_MAX_PAYLOAD_LENGTH = 8,  // Maximum data length in a Classical CAN frame.

  CAN_TYPE_OFFSET = 0,                // Type byte in every payload.
  CAN_SEQUENCE_OFFSET = 1,            // Sequence byte in every payload.
  CAN_PARAMETERS_OFFSET = 2,          // Start of the rotation angle or wait duration.
  CAN_REQUEST_SESSION_OFFSET = 2,     // Start of the session token in a 7-byte request.
  CAN_REPLY_VALUE_OFFSET = 2,         // Reply value interpreted according to its type.
  CAN_REPLY_SESSION_OFFSET = 3,       // Start of the session token in an 8-byte reply.
  CAN_ROTATION_FLAGS_OFFSET = 6,      // Packed direction and RPM in a rotation payload.
  CAN_ROTATION_DIRECTION_MASK = 1,    // Direction bit in the flags byte.
  CAN_ROTATION_RPM_SHIFT = 1,         // Shift used to pack RPM above the direction bit.

  CAN_REQUEST_LENGTH = 7, // Type, sequence, little-endian session token, and CRC.
  CAN_REPLY_LENGTH = 8,   // Type, sequence, value, little-endian session token, and CRC.
  CAN_ROTATE_LENGTH = 8,  // Type, sequence, little-endian float angle, flags, and CRC.
  CAN_WAIT_LENGTH = 7,    // Type, sequence, little-endian duration in milliseconds, and CRC.
  CAN_CRC_LENGTH = 1,     // Size of the trailing CRC-8 in bytes.
  CAN_U32_LENGTH = 4      // Size of a 32-bit wire integer in bytes.
};

// Result of applying or delivering an addressed CAN request.
enum CanCommandResult {
  CAN_ACCEPTED = 0,        // Pump applied the request and replies with ACK.
  CAN_INVALID_COMMAND = 1, // Pump rejected the type or parameters.
  CAN_BUFFER_FULL = 2,     // Master command queue or pump operation queue is full.
  CAN_BUFFER_EMPTY = 3,    // Pump received a start request with no queued operations.
  CAN_COMMAND_TIMEOUT = 4, // Master received no ACK or NACK within the retry limit.
  CAN_SESSION_LOST = 5     // Master has no usable session for the target pump.
};

// Writes a 32-bit integer to four bytes in little-endian wire order.
static inline void writeWireU32(uint8_t *bytes, uint32_t value) {
  for (uint8_t i = 0; i < CAN_U32_LENGTH; ++i) {
    bytes[i] = (uint8_t)(value >> (8 * i));
  }
}

// Reads a little-endian 32-bit integer from four payload bytes.
static inline uint32_t readWireU32(const uint8_t *bytes) {
  uint32_t value = 0;
  for (uint8_t i = 0; i < CAN_U32_LENGTH; ++i) {
    value |= (uint32_t)bytes[i] << (8 * i);
  }
  return value;
}

// Folds one byte into the CRC-8/SAE-J1850 accumulator.
static inline uint8_t updateCanCrc8(uint8_t crc, uint8_t byte) {
  crc ^= byte;
  for (uint8_t bit = 0; bit < 8; ++bit) {
    crc = (uint8_t)((crc << 1) ^ ((crc & 0x80) ? 0x1D : 0));
  }
  return crc;
}

// Computes CRC-8/SAE-J1850 over the standard ID (LE16), DLC, optional
// session, and payload preceding the CRC byte. Pass zero when the session is
// already in the payload.
static inline uint8_t canFrameCrc(uint16_t id, uint8_t dlc, const uint8_t *data,
                                  uint32_t implicitSession) {
  uint8_t crc = updateCanCrc8(0xFF, (uint8_t)id);
  crc = updateCanCrc8(crc, (uint8_t)(id >> 8));
  crc = updateCanCrc8(crc, dlc);
  if (implicitSession != 0) {
    for (uint8_t i = 0; i < CAN_U32_LENGTH; ++i) {
      crc = updateCanCrc8(crc, (uint8_t)(implicitSession >> (8 * i)));
    }
  }
  for (uint8_t i = 0; i < dlc - CAN_CRC_LENGTH; ++i) {
    crc = updateCanCrc8(crc, data[i]);
  }
  return crc ^ 0xFF;
}

// Checks payload length before validating the last byte against the frame CRC.
static inline bool isCanFrameValid(uint16_t id, uint8_t dlc, const uint8_t *data,
                                   uint32_t implicitSession) {
  return dlc >= CAN_MIN_PAYLOAD_LENGTH && dlc <= CAN_MAX_PAYLOAD_LENGTH &&
         data[dlc - CAN_CRC_LENGTH] == canFrameCrc(id, dlc, data, implicitSession);
}

// Returns the payload length for a validated ROTATE or QUEUE_WAIT type.
static inline uint8_t canOperationLength(uint8_t type) {
  return type == ROTATE ? CAN_ROTATE_LENGTH : CAN_WAIT_LENGTH;
}
