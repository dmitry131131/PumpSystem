#pragma once

#include <stdint.h>

// Copies between floats and their native byte representation.
class FloatConverter final {
public:
  // Reads a float from four bytes in the target's native byte order.
  static float bytesToFloat(const uint8_t *bytes);

  // Copies the float in native byte order into a buffer of at least four bytes.
  static void floatToBytes(float value, uint8_t *buffer);

private:
  // Prevents callers from instantiating the conversion utility.
  FloatConverter() = default;
};