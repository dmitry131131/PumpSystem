#pragma once

#include <stdint.h>

// A4988 motor driver pins.
const unsigned DIR_PIN = 8;    // Motor direction output.
const unsigned STEP_PIN = 3;   // Step pulse output.
const unsigned MS1_PIN = 6;    // Microstep selection bit 0.
const unsigned MS2_PIN = 5;    // Microstep selection bit 1.
const unsigned MS3_PIN = 4;    // Microstep selection bit 2.
const unsigned ENABLE_PIN = 7; // Active-low driver enable.

const unsigned STEPS_PER_REV = 200; // Full steps per motor revolution.

// Indicators on the Arduino Nano analog pin header.
const unsigned GREEN_INDICATOR_PIN = 17; // A3, master registered.
const unsigned RED_INDICATOR_PIN = 14;   // A0, rotation in progress.

// Active-low motor limits.
const unsigned FORWARD_SWITCH_PIN = 15; // A1 input treated by the firmware as the forward limit.
const unsigned REVERSE_SWITCH_PIN = 16; // A2 input treated by the firmware as the reverse limit.

// MCP2515 hardware connection.
const unsigned CS_PIN = 10; // SPI chip select.
const unsigned INT_PIN = 2; // Active-low receive interrupt.

const uint8_t PUMP_CAN_ID = 110;                         // Address of this pump.
const unsigned long REGISTRATION_RETRY_MS = 500;         // Delay between registration attempts.
const unsigned long MASTER_ATTENDANCE_TIMEOUT_MS = 4000; // Time without a master presence check.
