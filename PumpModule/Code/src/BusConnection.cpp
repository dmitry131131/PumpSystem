#include <Arduino.h>
#include <util/atomic.h>
#include "Config.hpp"
#include "BusConnection.hpp"
#include "FIFO.h"

namespace {
// Number of frames retained in the software receive queue.
constexpr uint8_t CAN_RX_CAPACITY = 16;
// Number of frames retained in the software transmit queue, including the active frame.
constexpr uint8_t CAN_TX_CAPACITY = 16;
// MCP2515 SPI opcode for updating masked bits in a register.
constexpr uint8_t MCP_BIT_MODIFY = 0x05;
// MCP2515 address of the interrupt enable register.
constexpr uint8_t MCP_CANINTE = 0x2B;
// MCP2515 address of the interrupt flag register.
constexpr uint8_t MCP_CANINTF = 0x2C;
// MCP2515 address of the transmit buffer 0 control register.
constexpr uint8_t MCP_TXB0CTRL = 0x30;
// Transmit request bit in the transmit buffer control register.
constexpr uint8_t TXREQ = 0x08;
// Maximum time in milliseconds to leave a frame pending in hardware.
constexpr unsigned long FRAME_TX_TIMEOUT_MS = 50;
// Interrupt enable mask for both MCP2515 receive buffers.
constexpr uint8_t RX_INTERRUPTS = MCP2515::CANINTF_RX0IF | MCP2515::CANINTF_RX1IF;
// Transmit buffer 0 request bit in the READ STATUS response.
constexpr uint8_t STATUS_TX0REQ = 0x04;

// Borrowed controller used by the receive interrupt after successful initialization.
MCP2515 *receiveController;
// Static frame storage backing the receive queue.
can_frame rxFrames[CAN_RX_CAPACITY];
// Receive queue written in the ISR and read with interrupts masked.
fifo_descriptor rxQueue;

// Static frame storage backing the transmit queue.
can_frame txFrames[CAN_TX_CAPACITY];
// Transmit queue serviced by the main loop.
fifo_descriptor txQueue;
// True while the queue head has been submitted to hardware and awaits retirement.
bool txInFlight;
// Millis tick when the queue head was submitted to hardware.
unsigned long txStartedMs;

// Updates the masked bits of an MCP2515 register using BIT MODIFY.
// Preserves other bits, including flags set by the MCP2515 itself.
// Uses direct SPI access because the driver's modifyRegister() method is private.
void modifyRegister(uint8_t address, uint8_t mask, uint8_t value) {
  SPI.beginTransaction(SPISettings(8000000, MSBFIRST, SPI_MODE0));
  digitalWrite(CS_PIN, LOW);

  SPI.transfer(MCP_BIT_MODIFY);
  SPI.transfer(address);
  SPI.transfer(mask);
  SPI.transfer(value);

  digitalWrite(CS_PIN, HIGH);
  SPI.endTransaction();
}

// Called from the ISR. Moves a frame from RXB0 or RXB1 into the software FIFO.
// A successful readMessage() clears RXnIF and releases the hardware buffer.
// Drops the incoming frame when the FIFO is full, preserving the queued frames.
void queueReceivedFrame(MCP2515::RXBn buffer, uint8_t flag) {
  can_frame frame = {};
  if (receiveController->readMessage(buffer, &frame) != MCP2515::ERROR_OK) {
    // The driver leaves RXnIF set when it rejects an invalid DLC.
    modifyRegister(MCP_CANINTF, flag, 0);
    return;
  }
  (void)fifo_add(&rxQueue, &frame);
}

// MCP2515 INT handler. Reads one frame from each ready receive buffer.
// If more frames arrive during reception, a low INT level triggers the ISR again.
void receiveCanInterrupt() {
  uint8_t flags = receiveController->getInterrupts();
  if (flags & MCP2515::CANINTF_RX0IF) {
    queueReceivedFrame(MCP2515::RXB0, MCP2515::CANINTF_RX0IF);
  }
  if (flags & MCP2515::CANINTF_RX1IF) {
    queueReceivedFrame(MCP2515::RXB1, MCP2515::CANINTF_RX1IF);
  }
}

} // namespace

// Initializes the queues and installs an interrupt for the hardware receive buffers.
MCP2515::ERROR initCan(MCP2515 &controller) {
  detachInterrupt(digitalPinToInterrupt(INT_PIN));
  
  ATOMIC_BLOCK(ATOMIC_RESTORESTATE) {
    fifo_create_static(&rxQueue, rxFrames, CAN_RX_CAPACITY, sizeof(rxFrames[0]));
    fifo_create_static(&txQueue, txFrames, CAN_TX_CAPACITY, sizeof(txFrames[0]));
  }
  
  txInFlight = false;
  if (controller.reset() != MCP2515::ERROR_OK ||
      controller.setBitrate(CAN_50KBPS, MCP_8MHZ) != MCP2515::ERROR_OK ||
      controller.setFilterMask(MCP2515::MASK0, false, 0x7FF) != MCP2515::ERROR_OK ||
      controller.setFilterMask(MCP2515::MASK1, false, 0x7FF) != MCP2515::ERROR_OK) {
    return MCP2515::ERROR_FAIL;
  }
  
  for (uint8_t i = MCP2515::RXF0; i <= MCP2515::RXF5; ++i) {
    if (controller.setFilter(static_cast<MCP2515::RXF>(i), false, PUMP_CAN_ID) !=
        MCP2515::ERROR_OK) {
      return MCP2515::ERROR_FAIL;
    }
  }
  
  if (controller.setNormalMode() != MCP2515::ERROR_OK) {
    return MCP2515::ERROR_FAIL;
  }

  receiveController = &controller;
  pinMode(INT_PIN, INPUT_PULLUP);
  modifyRegister(MCP_CANINTE, 0xFF, RX_INTERRUPTS);
  uint8_t irq = digitalPinToInterrupt(INT_PIN);
  SPI.usingInterrupt(irq);
  attachInterrupt(irq, receiveCanInterrupt, LOW);
  
  return MCP2515::ERROR_OK;
}

// Reads the receive queue atomically with respect to its interrupt producer.
bool dequeueCanFrame(can_frame &frame) {
  bool received;
  ATOMIC_BLOCK(ATOMIC_RESTORESTATE) { received = fifo_get(&rxQueue, &frame); }
  return received;
}

// Retires the previous hardware transmission before submitting the next queued frame.
void serviceCanTx(MCP2515 &controller) {
  if (controller.getStatus() & STATUS_TX0REQ) {
    if (millis() - txStartedMs >= FRAME_TX_TIMEOUT_MS) {
      modifyRegister(MCP_TXB0CTRL, TXREQ, 0);
    }
    return;
  }
  
  if (txInFlight) {
    // Expired replies can be regenerated by an application-level retry.
    fifo_discard(&txQueue, 1, E_FIFO_FRONT);
    txInFlight = false;
  }

  can_frame frame;
  if (fifo_peek(&txQueue, &frame)) {
    modifyRegister(MCP_CANINTF, MCP2515::CANINTF_TX0IF, 0);
    txStartedMs = millis();
    txInFlight = true;
    controller.sendMessage(MCP2515::TXB0, &frame);
  }
}

// Encodes the pump registration request with the session stored in the payload.
bool queueCanRegistration(uint32_t session) {
  can_frame frame = {};
  frame.can_id = CAN_PUMP_REPLY_BASE + PUMP_CAN_ID;
  frame.can_dlc = CAN_REQUEST_LENGTH;
  frame.data[CAN_TYPE_OFFSET] = REGISTRATION_REQUEST;
  writeWireU32(&frame.data[CAN_REQUEST_SESSION_OFFSET], session);
  frame.data[CAN_REQUEST_LENGTH - CAN_CRC_LENGTH] =
      canFrameCrc(frame.can_id, frame.can_dlc, frame.data, 0);
  
  return fifo_add(&txQueue, &frame);
}

// Encodes the reply or notification on the CAN ID associated with this pump.
bool queueCanReply(uint8_t type, uint8_t seq, uint8_t value, uint32_t session) {
  can_frame frame = {};
  frame.can_id = CAN_PUMP_REPLY_BASE + PUMP_CAN_ID;
  frame.can_dlc = CAN_REPLY_LENGTH;
  frame.data[CAN_TYPE_OFFSET] = type;
  frame.data[CAN_SEQUENCE_OFFSET] = seq;
  frame.data[CAN_REPLY_VALUE_OFFSET] = value;
  writeWireU32(&frame.data[CAN_REPLY_SESSION_OFFSET], session);
  frame.data[CAN_REPLY_LENGTH - CAN_CRC_LENGTH] =
      canFrameCrc(frame.can_id, frame.can_dlc, frame.data, 0);
  return fifo_add(&txQueue, &frame);
}
