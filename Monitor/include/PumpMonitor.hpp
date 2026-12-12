#pragma once

#include <condition_variable>
#include <functional>
#include <map>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <thread>

#include "UART.hpp"

// Manages the Master connection, pump settings, and rotation requests on behalf
// of the UI.
class PumpMonitor final {
  static constexpr int FULL_STEPS_PER_TURN = 200; // Full steps per turn on the pump motor.
  static constexpr int MICROSTEP_MULTIPLIER = 16; // Microsteps per full step in the firmware.

public:
  // The current AVR firmware counts pulses in a 16-bit unsigned integer.
  // With 200 full steps/revolution and 16 microsteps, 20 turns fit.
  static constexpr int MAX_TURNS = 20;
  // Motor resolution used to convert a volume to a whole number of pulses.
  static constexpr int MICROSTEPS_PER_TURN = FULL_STEPS_PER_TURN * MICROSTEP_MULTIPLIER;
  // First pump ID accepted by Monitor.
  static constexpr int MIN_PUMP_ID = 101;
  // Last pump ID accepted by Monitor.
  static constexpr int MAX_PUMP_ID = 255;

  // Current phase of the Master connection or automatic search.
  enum class Connection { DISCONNECTED, CONNECTING, SEARCHING, CANCELLING_SEARCH, CONNECTED };

  // Units accepted by manual rotation.
  enum class RotationUnit { TURNS, MICROLITERS };

  // User-defined name and calibrated volume per turn in microliters, if set.
  struct PumpSettings final {
    std::string name;                               // User-defined display name.
    std::optional<double> volumePerTurnMicroliters; // Empty until a volume is specified.
  };

  // Stores a pump's current status alongside its user settings.
  struct Pump final {
    PumpState status = PUMP_DISABLE; // Defaults to offline until Master reports a status.
    PumpSettings settings;           // Name and volume settings retained across connections.
  };

  // Tracks command dispatch and provides feedback for the selected pump.
  struct RotationResult final {
    std::uint8_t pumpId; // Pump targeted by the command.
    bool pending;        // True until dispatch finishes.
    bool error;          // True if dispatch failed.
    std::string message; // Status text shown in the UI.
  };

  // Holds one calibration trial until the operator applies or discards it.
  struct CalibrationTrial final {
    std::uint8_t pumpId;         // Pump used for the trial.
    double targetVolume;         // Requested volume in microliters.
    double initialVolumePerTurn; // Applied setting used to calculate the trial
                                 // rotation.
    double turns;                // Commanded turns after rounding to whole microsteps.

    bool pending;      // True until command dispatch finishes.
    std::string error; // Reason the trial cannot be used, if any.
  };

  // A copy of the connection, known pumps, and active operations for the UI.
  struct Snapshot final {
    Connection connection = Connection::DISCONNECTED; // Current connection or search phase.
    std::string port;                                 // Selected or connected Master port.
    std::string searchPort;                           // Candidate currently being probed.
    bool connectionLost = false; // Indicates that an established session ended unexpectedly.
    std::string connectionError; // Most recent connection error, if any.

    std::map<std::uint8_t, Pump> pumps;          // Known pumps indexed by ID.
    std::optional<RotationResult> rotation;      // Latest rotation dispatch status, if available.
    std::optional<CalibrationTrial> calibration; // Current trial, including any dispatch error.
  };

  // Starts the UART worker and registers a callback for state changes.
  PumpMonitor(std::string defaultPort, std::uint32_t baudRate, std::function<void()> notifyChanged);

  // Requests worker shutdown and waits for it to finish.
  void stop();

  // Queues registration on the specified port. Returns an error if the request
  // is rejected.
  std::string connect(std::string port);

  // Starts an asynchronous search for Master. Returns an error if a connection
  // or search is active.
  std::string findMaster();

  // Requests cancellation of the active automatic search.
  void cancelMasterSearch();

  // Queues whole turns or converts a volume using the pump's current settings.
  // An empty result means the request was accepted.
  std::string rotate(int pumpId, double amount, RotationDirection direction,
                     RotationUnit unit = RotationUnit::TURNS);

  // Queues a forward rotation using the pump's current volume setting.
  std::string startCalibration(int pumpId, double targetVolume);

  // Calculates and applies microliters per turn from the operator's
  // measurement.
  std::string applyCalibration(int pumpId, double measuredVolume);

  // Discards the trial once dispatch has finished.
  std::string resetCalibration(int pumpId);

  // Adds a new pump with an offline status and empty settings.
  std::string addPump(int pumpId);

  // Updates the settings of an existing pump while preserving its status.
  std::string updatePumpSettings(int pumpId, PumpSettings settings);

  // Validates all settings before merging them by pump ID. New pumps start
  // offline.
  std::string importPumpSettings(std::map<int, PumpSettings> settings);

  // Returns a thread-safe copy of the current monitor state.
  Snapshot snapshot() const;

private:
  // Possible outcomes of a registration attempt on one port.
  enum class RegistrationStatus { FOUND, TIMEOUT, OPEN_ERROR, UART_ERROR, CANCELLED };

  // Carries the registration outcome and an error message when applicable.
  struct RegistrationResult final {
    RegistrationStatus status; // Outcome of the port probe.
    std::string error;         // Failure detail, if available.
  };

  // Stores the target pump, angle, and direction for a queued command.
  struct RotationRequest final {
    std::uint8_t pumpId;         // Address of the target pump.
    float degrees;               // Angle sent to Master.
    RotationDirection direction; // Direction of motor rotation.
    bool calibration;            // Whether dispatch also updates the active trial.
  };

  // Waits for connection requests and runs registered UART sessions.
  void run(std::stop_token stop);

  // Updates the shared disconnected state and resets connection-dependent work.
  void markDisconnected(bool connected, std::stop_token cancel, std::string error);

  // Probes eligible ports, trying the preferred port first when available.
  // Leaves the matching port open.
  std::string searchForMaster(std::stop_token stop, std::stop_token cancel,
                              const std::string &preferredPort);

  // Returns the transport log label for a registration outcome.
  static std::string_view registrationStatusName(RegistrationStatus status);

  // Opens one port and waits for a valid Master registration response.
  RegistrationResult registerMaster(const std::string &port, std::stop_token stop,
                                    std::stop_token cancel = {});

  // Polls Master, receives pump status frames, and dispatches queued rotations.
  void runSession(std::stop_token stop);

  // Updates the reported pump status and adds an unknown pump when first seen.
  void handleStatus(const UartFrame &message);

  // Applies a reported pump command error to the current rotation or calibration.
  void handlePumpCommandError(const UartFrame &message);

  // Rechecks a queued rotation, sends its UART frames, and publishes the
  // dispatch result.
  void sendPendingRotation();

  // Sends the three UART frames used to request one addressed rotation.
  void sendRotationFrames(const RotationRequest &request);

  // Validates and queues a manual rotation or a calibration trial.
  std::string queueRotation(int pumpId, double amount, RotationDirection direction,
                            RotationUnit unit, bool calibration);

  // Converts a volume in microliters to an angle. Call with the mutex held.
  std::string configureVolumeRotation(RotationRequest &request, double amount);

  // Checks for an active, usable trial on the given pump. Call with the mutex
  // held.
  bool hasActiveCalibration(int pumpId) const;

  // Returns why a rotation cannot be sent based on connection, pump status, and
  // direction.
  std::string rotationError(const RotationRequest &request) const;

  const std::uint32_t baudRate;              // Baud rate used for all port attempts.
  const std::function<void()> notifyChanged; // Notifies the UI when the monitor state changes.

  mutable std::mutex mutex; // Protects the snapshot, search stop source, and rotation queue.
  std::condition_variable_any wake; // Wakes the worker for a connection or search request.
  Snapshot state;                   // Shared state published to the UI.
  std::stop_source searchStop{std::nostopstate};  // Cancels the current search without stopping the
                                                  // worker.
  std::optional<RotationRequest> rotationRequest; // Single rotation request awaiting dispatch.

  // The worker owns the transport and must stop before its members are destroyed.
  SerialTransport transport; // Worker-owned UART connection and event log.
  std::jthread worker;       // Runs registration, automatic search, and UART sessions.
};
