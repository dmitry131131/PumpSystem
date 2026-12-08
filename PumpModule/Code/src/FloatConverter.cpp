#include "FloatConverter.hpp"
#include <string.h>

// Copies the float bytes into the caller-provided buffer.
void FloatConverter::floatToBytes(float value, uint8_t *buffer) {
  memcpy(buffer, &value, sizeof(float));
}

// Reads a float using a byte copy so the input need not be aligned.
float FloatConverter::bytesToFloat(const uint8_t *bytes) {
  float value;
  memcpy(&value, bytes, sizeof(float));
  return value;
}
