#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "BusConnectionConfig.h"

enum {
  CAN_PUMP_REPLY_BASE = 0x100,
  CAN_MIN_PAYLOAD_LENGTH = 3, // Type, sequence, CRC.
  CAN_MAX_PAYLOAD_LENGTH = 8,

  CAN_TYPE_OFFSET = 0,
  CAN_SEQUENCE_OFFSET = 1,
  CAN_PARAMETERS_OFFSET = 2,
  CAN_REQUEST_SESSION_OFFSET = 2,
  CAN_REPLY_VALUE_OFFSET = 2,
  CAN_REPLY_SESSION_OFFSET = 3,
  CAN_ROTATION_FLAGS_OFFSET = 6,
  CAN_ROTATION_DIRECTION_MASK = 1,
  CAN_ROTATION_RPM_SHIFT = 1,

  CAN_REQUEST_LENGTH = 7, // Type, sequence, session LE32, CRC.
  CAN_REPLY_LENGTH = 8,   // Type, sequence, value, session LE32, CRC.
  CAN_ROTATE_LENGTH = 8,  // Type, sequence, float LE32, direction | RPM << 1, CRC.
  CAN_WAIT_LENGTH = 7,    // Type, sequence, duration LE32, CRC.
  CAN_CRC_LENGTH = 1,
  CAN_U32_LENGTH = 4
};

// Result returned in a negative CAN acknowledgment or reported to Monitor.
enum CanCommandResult {
  CAN_ACCEPTED = 0,
  CAN_INVALID_COMMAND = 1,
  CAN_BUFFER_FULL = 2,
  CAN_BUFFER_EMPTY = 3,
  CAN_COMMAND_TIMEOUT = 4,
  CAN_SESSION_LOST = 5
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

// Returns the payload length of a ROTATE or QUEUE_WAIT frame.
static inline uint8_t canOperationLength(uint8_t type) {
  return type == ROTATE ? CAN_ROTATE_LENGTH : CAN_WAIT_LENGTH;
}
