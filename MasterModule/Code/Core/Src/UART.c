#include "UART.h"

#include <string.h>

_Static_assert(sizeof(UartFrame) == UART_FRAME_LENGTH, "Unexpected UART frame layout");

// Zeroes unused payload bytes and initializes the outbound data frame.
UartFrame createUartDataFrame(uint8_t deviceId, UartDataType type) {
  return (UartFrame){
      .messageType = UART_DATA,
      .deviceId = deviceId,
      .size = 1,
      .data = {[UART_TYPE_OFFSET] = type},
  };
}

// Decodes the legacy fields without requiring aligned source bytes.
UartFrame decodeLegacyUartHeader(uint8_t data[sizeof(UartFrame)]) {
  enum { LEGACY_TYPE_OFFSET = 0, LEGACY_DEVICE_OFFSET = 3 };
  UartFrame frame = {0};
  UartFrameType type;
  uint32_t deviceId;
  memcpy(&type, &data[LEGACY_TYPE_OFFSET], sizeof(type));
  memcpy(&deviceId, &data[LEGACY_DEVICE_OFFSET], sizeof(deviceId));
  frame.messageType = type;
  frame.deviceId = deviceId;
  return frame;
}
