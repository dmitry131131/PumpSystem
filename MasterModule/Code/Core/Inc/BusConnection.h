#pragma once

#include "stm32f1xx_hal.h"
#include "CANProtocol.h"

// Standard CAN data frame received from the HAL.
typedef struct {
  CAN_RxHeaderTypeDef header;           // Identifier, DLC, and receive metadata.
  uint8_t data[CAN_MAX_PAYLOAD_LENGTH]; // Storage for the received payload.
} CanRxFrame;

// Standard CAN data frame ready to pass to the HAL.
typedef struct {
  CAN_TxHeaderTypeDef header;           // Identifier, DLC, and transmit flags.
  uint8_t data[CAN_MAX_PAYLOAD_LENGTH]; // Payload bytes in wire order.
} CanTxFrame;

// Builds a 7-byte frame carrying an explicit session token.
CanTxFrame createSessionFrame(uint16_t id, uint8_t type, uint8_t seq, uint32_t session);

// Builds an 8-byte rotation or 7-byte wait frame with the session bound into the CRC.
CanTxFrame createOperationFrame(uint16_t id, uint8_t type, uint8_t seq, const uint8_t *parameters,
                                uint32_t session);
