#pragma once

#include "BusConnectionConfig.h"

// Returns the multiplier selected by the driver's microstep pins.
unsigned microstepMultiplier();

// Configures the driver's microstep pins for a supported multiplier.
void setMicrostepMultiplier(unsigned multiplier);

// Rotates by the given angle and speed and stops early if the callback returns false.
void rotate(RotationDirection direction, double angleDegrees, unsigned rpm,
            bool (*serviceCan)() = nullptr);
