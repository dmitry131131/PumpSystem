#include "BusConnection.h"

#include <string.h>

// Sets the HAL metadata and the common type and sequence payload bytes.
static CanTxFrame createFrame(uint16_t id, uint8_t type, uint8_t seq, uint8_t length) {
  CanTxFrame frame = {
      .header = {.StdId = id, .IDE = CAN_ID_STD, .RTR = CAN_RTR_DATA, .DLC = length},
      .data = {[CAN_TYPE_OFFSET] = type, [CAN_SEQUENCE_OFFSET] = seq},
  };
  return frame;
}

// Encodes the session in the payload before computing the CRC.
CanTxFrame createSessionFrame(uint16_t id, uint8_t type, uint8_t seq, uint32_t session) {
  CanTxFrame frame = createFrame(id, type, seq, CAN_REQUEST_LENGTH);
  writeWireU32(&frame.data[CAN_REQUEST_SESSION_OFFSET], session);
  frame.data[CAN_REQUEST_LENGTH - CAN_CRC_LENGTH] =
      canFrameCrc(id, CAN_REQUEST_LENGTH, frame.data, 0);
  return frame;
}

// Copies operation parameters and computes the CRC with the implicit session.
CanTxFrame createOperationFrame(uint16_t id, uint8_t type, uint8_t seq, const uint8_t *parameters,
                                uint32_t session) {
  uint8_t length = canOperationLength(type);
  CanTxFrame frame = createFrame(id, type, seq, length);
  memcpy(&frame.data[CAN_PARAMETERS_OFFSET], parameters,
         length - CAN_PARAMETERS_OFFSET - CAN_CRC_LENGTH);
  frame.data[length - CAN_CRC_LENGTH] = canFrameCrc(id, length, frame.data, session);
  return frame;
}
