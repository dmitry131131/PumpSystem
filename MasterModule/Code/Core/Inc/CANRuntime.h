#pragma once

#include "stm32f1xx_hal.h"

#include "Device.h"
#include "FIFO.h"

// Services one iteration of CAN reception, timeouts, and frame transmission.
void serviceCan(CAN_HandleTypeDef *can, fifo_t rxQueue);

// Adds a command to one pump's queue if its session and queue allow it.
void queuePumpCommand(uint8_t pumpId, struct PumpCommand command);

// Applies a general stop by prioritizing a stop command for every known pump.
void stopAllPumps(void);
