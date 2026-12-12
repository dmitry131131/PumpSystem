#include "Rotation.hpp"

#include <Arduino.h>

#include "Config.hpp"

namespace {
// Converts RPM into a step period measured in microseconds.
constexpr unsigned long MICROSECONDS_PER_MINUTE = 60000000L;
// Converts an angle in degrees to a fraction of a motor revolution.
constexpr unsigned DEGREES_PER_TURN = 360;
// Requested high time in microseconds for each STEP pulse.
constexpr unsigned STEP_PULSE_US = 10;
// Minimum high time in microseconds enforced by the pulse generator.
constexpr unsigned MIN_STEP_PULSE_US = 2;

// Bit used to represent the MS1 pin in a microstep selection.
constexpr unsigned MS1_MASK = 1U << 0;
// Bit used to represent the MS2 pin in a microstep selection.
constexpr unsigned MS2_MASK = 1U << 1;
// Bit used to represent the MS3 pin in a microstep selection.
constexpr unsigned MS3_MASK = 1U << 2;

// Emits one motor step while respecting the driver's minimum pulse width.
void pulseStep(unsigned durationUs) {
  const unsigned pulseUs = durationUs > MIN_STEP_PULSE_US ? durationUs : MIN_STEP_PULSE_US;
  digitalWrite(STEP_PIN, HIGH);
  delayMicroseconds(pulseUs);
  digitalWrite(STEP_PIN, LOW);
}

// Writes the three microstep-selection inputs together by their bit mask.
void writeMicrostepPins(unsigned mask) {
  digitalWrite(MS1_PIN, (mask & MS1_MASK) ? HIGH : LOW);
  digitalWrite(MS2_PIN, (mask & MS2_MASK) ? HIGH : LOW);
  digitalWrite(MS3_PIN, (mask & MS3_MASK) ? HIGH : LOW);
}
} // namespace

// Drives the requested pulses and services CAN between steps while the motor is enabled.
void rotate(RotationDirection direction, double angleDegrees, unsigned rpm, bool (*serviceCan)()) {
  digitalWrite(DIR_PIN, direction);
  const unsigned long stepPeriodUs =
      MICROSECONDS_PER_MINUTE / (rpm * STEPS_PER_REV * microstepMultiplier());
  digitalWrite(ENABLE_PIN, LOW);

  const size_t stepCount = static_cast<unsigned>(angleDegrees * STEPS_PER_REV *
                                                 microstepMultiplier() / DEGREES_PER_TURN);
  for (size_t i = 0; i < stepCount; ++i) {
    const unsigned long stepStartedUs = micros();
    pulseStep(STEP_PULSE_US);
    if (serviceCan && !serviceCan()) {
      break;
    }
    const unsigned long elapsedUs = micros() - stepStartedUs;
    if (elapsedUs < stepPeriodUs) {
      delayMicroseconds(stepPeriodUs - elapsedUs);
    }
  }

  digitalWrite(ENABLE_PIN, HIGH);
}

// Decodes the pin selection, using 16 microsteps for an unrecognized combination.
unsigned microstepMultiplier() {
  const bool ms1 = digitalRead(MS1_PIN);
  const bool ms2 = digitalRead(MS2_PIN);
  const bool ms3 = digitalRead(MS3_PIN);
  const unsigned mask = (ms1 ? MS1_MASK : 0U) | (ms2 ? MS2_MASK : 0U) | (ms3 ? MS3_MASK : 0U);

  switch (mask) {
  case 0:
    return 1;
  case MS1_MASK:
    return 2;
  case MS2_MASK:
    return 4;
  case MS1_MASK | MS2_MASK:
    return 8;
  case MS1_MASK | MS2_MASK | MS3_MASK:
  default:
    return 16;
  }
}

// Selects the driver's pin mask for the requested multiplier.
void setMicrostepMultiplier(unsigned multiplier) {
  switch (multiplier) {
  case 1:
    writeMicrostepPins(0);
    break;
  case 2:
    writeMicrostepPins(MS1_MASK);
    break;
  case 4:
    writeMicrostepPins(MS2_MASK);
    break;
  case 8:
    writeMicrostepPins(MS1_MASK | MS2_MASK);
    break;
  case 16:
    writeMicrostepPins(MS1_MASK | MS2_MASK | MS3_MASK);
    break;
  default:
    // Keep the previous setting for unsupported multipliers.
    break;
  }
}
