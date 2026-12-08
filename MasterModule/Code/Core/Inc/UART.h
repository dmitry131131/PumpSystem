#pragma once

#include "UARTConnectionConfig.h"

// Builds a one-byte UART data payload addressed to the given device.
UartFrame createUartDataFrame(uint8_t deviceId, UartDataType type);

// Reads the type and device address from the older UART header layout.
UartFrame decodeLegacyUartHeader(uint8_t data[sizeof(UartFrame)]);
