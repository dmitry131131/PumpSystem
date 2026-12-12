#pragma once

#include <SPI.h>
#include <mcp2515.h>

#include "CANProtocol.h"

// Configures the controller to receive addressed frames and enables RX interrupts.
MCP2515::ERROR initCan(MCP2515 &controller);

// Copies and removes one received CAN frame, or returns false if the queue is empty.
bool dequeueCanFrame(can_frame &frame);

// Advances the transmit queue and cancels expired hardware transmissions.
void serviceCanTx(MCP2515 &controller);

// Queues a 7-byte pump registration request for the current session.
bool queueCanRegistration(uint32_t session);

// Queues an 8-byte reply or limit notification. Returns false if the queue is full.
bool queueCanReply(uint8_t type, uint8_t seq, uint8_t value, uint32_t session);
