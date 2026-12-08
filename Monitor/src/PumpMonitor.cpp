#include "PumpMonitor.hpp"
#include "CANProtocol.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <limits>
#include <stdexcept>
#include <utility>

namespace {
using namespace std::chrono_literals;

// Maximum time to wait for a master registration reply on one port.
constexpr auto REGISTRATION_TIMEOUT = 3s;
// Time between UART presence checks in an active master session.
constexpr auto MASTER_POLL_INTERVAL = std::chrono::milliseconds{UART_POLL_INTERVAL_MS};
// Unanswered polls allowed at a poll deadline before treating the session as lost.
constexpr unsigned MAX_TOLERATED_MASTER_MISSES = 2;
// Motor speed used for manual rotations and calibration trials.
constexpr std::uint8_t MANUAL_RPM = 6;
// Converts motor turns to the angle in a UART rotation payload.
constexpr int DEGREES_PER_TURN = 360;
// Feedback shown when a change would interfere with an active trial.
constexpr auto CALIBRATION_IN_PROGRESS = "Сначала завершите или сбросьте калибровку этого насоса.";

// Checks that an ID is in the range supported by Monitor.
bool validPumpId(int id) {
  return id >= PumpMonitor::MIN_PUMP_ID && id <= PumpMonitor::MAX_PUMP_ID;
}

// Returns a validation error for an invalid ID or volume setting.
std::string settingsError(int id, const PumpMonitor::PumpSettings &settings) {
  if (!validPumpId(id)) {
    return "Введите корректный номер.";
  }
  const auto volume = settings.volumePerTurnMicroliters;
  if (volume && (!std::isfinite(*volume) || *volume <= 0)) {
    return "Объём за 1 оборот насоса №" + std::to_string(id) + " должен быть больше нуля.";
  }
  return {};
}

// Checks for the one-byte UART data shape used by status and session replies.
bool isStatusMessage(const UartFrame &message) {
  return message.messageType == UART_DATA && message.size == 1;
}

// Matches the one-byte response type and master address.
bool isMasterMessage(const UartFrame &message, UartDataType type) {
  return isStatusMessage(message) && message.deviceId == UART_MASTER_ADDRESS &&
         message.data[UART_TYPE_OFFSET] == type;
}

// Decodes a pump status type into availability and limit state.
std::optional<PumpState> pumpStatus(std::uint8_t type) {
  switch (type) {
  case UART_DEVICE_ONLINE:
  case UART_FORWARD_LOCK_RELEASED:
  case UART_REVERSE_LOCK_RELEASED:
    return PUMP_ENABLE;
  case UART_DEVICE_OFFLINE:
    return PUMP_DISABLE;
  case UART_FORWARD_LOCK_REACHED:
    return PUMP_BLOCKED_FORWARD;
  case UART_REVERSE_LOCK_REACHED:
    return PUMP_BLOCKED_REVERSE;
  default:
    return std::nullopt;
  }
}

// Translates the CAN command result for rotation and calibration feedback.
const char *pumpCommandErrorText(std::uint8_t result) {
  switch (result) {
  case CAN_COMMAND_TIMEOUT:
    return "Насос не подтвердил команду. Результат неизвестен.";
  case CAN_BUFFER_FULL:
    return "Очередь команд переполнена.";
  case CAN_BUFFER_EMPTY:
    return "В очереди насоса нет операций для запуска.";
  case CAN_SESSION_LOST:
    return "Связь с насосом потеряна.";
  default:
    return "Насос отклонил команду.";
  }
}
} // namespace

// Initializes the snapshot and starts its worker after all shared state is ready.
PumpMonitor::PumpMonitor(std::string defaultPort, std::uint32_t baudRate,
                         std::function<void()> notifyChanged)
    : baudRate(baudRate), notifyChanged(std::move(notifyChanged)),
      state{.port = std::move(defaultPort),
            .searchPort = {},
            .connectionError = {},
            .pumps = {},
            .rotation = {},
            .calibration = {}},
      worker([this](std::stop_token stop) { run(stop); }) {}

// Requests worker cancellation and joins before the caller destroys its dependencies.
void PumpMonitor::stop() {
  if (worker.joinable()) {
    worker.request_stop();
    worker.join();
  }
}

// Copies a consistent snapshot under the state mutex.
PumpMonitor::Snapshot PumpMonitor::snapshot() const {
  std::lock_guard lock(mutex);
  return state;
}

// Publishes a manual connection request and wakes the worker.
std::string PumpMonitor::connect(std::string port) {
  if (port.empty() || port.find('\0') != std::string::npos) {
    return "Укажите путь к последовательному порту.";
  }
  {
    std::lock_guard lock(mutex);
    if (state.connection != Connection::DISCONNECTED) {
      return "Подключение уже открыто или выполняется.";
    }
    state.connection = Connection::CONNECTING;
    state.port = std::move(port);
    state.connectionLost = false;
    state.connectionError.clear();
  }
  notifyChanged();
  wake.notify_one();
  return {};
}

// Creates a cancellation source and schedules a port search.
std::string PumpMonitor::findMaster() {
  {
    std::lock_guard lock(mutex);
    if (state.connection != Connection::DISCONNECTED) {
      return "Подключение уже открыто или выполняется.";
    }
    searchStop = std::stop_source{};
    state.connection = Connection::SEARCHING;
    state.connectionLost = false;
    state.connectionError.clear();
  }
  notifyChanged();
  wake.notify_one();
  return {};
}

// Signals the active search without stopping the worker.
void PumpMonitor::cancelMasterSearch() {
  {
    std::lock_guard lock(mutex);
    if (state.connection != Connection::SEARCHING) {
      return;
    }
    state.connection = Connection::CANCELLING_SEARCH;
    searchStop.request_stop();
  }
  notifyChanged();
}

// Inserts an offline pump without duplicating an existing entry.
std::string PumpMonitor::addPump(int pumpId) {
  if (!validPumpId(pumpId)) {
    return "Введите целый номер насоса от 3 до 255.";
  }
  {
    std::lock_guard lock(mutex);
    if (!state.pumps.try_emplace(static_cast<std::uint8_t>(pumpId)).second) {
      return "Насос с таким номером уже есть в списке.";
    }
  }
  notifyChanged();
  return {};
}

// Changes one pump while protecting the volume used by an active calibration.
std::string PumpMonitor::updatePumpSettings(int pumpId, PumpSettings settings) {
  if (const auto error = settingsError(pumpId, settings); !error.empty()) {
    return error;
  }
  {
    std::lock_guard lock(mutex);
    const auto pump = state.pumps.find(static_cast<std::uint8_t>(pumpId));
    if (pump == state.pumps.end()) {
      return "Насос с таким номером отсутствует в списке.";
    }
    if (hasActiveCalibration(pumpId) &&
        settings.volumePerTurnMicroliters != state.calibration->initialVolumePerTurn) {
      return CALIBRATION_IN_PROGRESS;
    }
    pump->second.settings = std::move(settings);
  }
  notifyChanged();
  return {};
}

// Validates the full import before updating settings under the mutex.
std::string PumpMonitor::importPumpSettings(std::map<int, PumpSettings> settings) {
  for (const auto &[id, pumpSettings] : settings) {
    if (const auto error = settingsError(id, pumpSettings); !error.empty()) {
      return error;
    }
  }
  {
    std::lock_guard lock(mutex);
    if (const auto &trial = state.calibration; trial && trial->error.empty()) {
      const auto imported = settings.find(trial->pumpId);
      if (imported != settings.end() &&
          imported->second.volumePerTurnMicroliters != trial->initialVolumePerTurn) {
        return CALIBRATION_IN_PROGRESS;
      }
    }
    for (auto &[id, pumpSettings] : settings) {
      state.pumps[static_cast<std::uint8_t>(id)].settings = std::move(pumpSettings);
    }
  }
  notifyChanged();
  return {};
}

// Queues a regular rotation using the requested unit.
std::string PumpMonitor::rotate(int pumpId, double amount, RotationDirection direction,
                                RotationUnit unit) {
  return queueRotation(pumpId, amount, direction, unit, false);
}

// Queues a forward trial using a requested volume in microliters.
std::string PumpMonitor::startCalibration(int pumpId, double targetVolume) {
  return queueRotation(pumpId, targetVolume, FORWARD, RotationUnit::MICROLITERS, true);
}

// Updates volume per turn from the measured volume and actual commanded turns.
std::string PumpMonitor::applyCalibration(int pumpId, double measuredVolume) {
  if (!std::isfinite(measuredVolume) || measuredVolume <= 0) {
    return "Введите измеренный объём больше нуля.";
  }
  {
    std::lock_guard lock(mutex);
    if (!hasActiveCalibration(pumpId) || state.calibration->pending) {
      return "Для этого насоса нет пробы, которую можно применить.";
    }
    const auto &trial = *state.calibration;
    const double volumePerTurn = measuredVolume / trial.turns;
    if (!std::isfinite(volumePerTurn) || volumePerTurn <= 0) {
      return "По этому замеру невозможно рассчитать объём за 1 оборот.";
    }
    state.pumps.at(trial.pumpId).settings.volumePerTurnMicroliters = volumePerTurn;
    state.calibration.reset();
  }
  notifyChanged();
  return {};
}

// Drops the finished or failed trial for the selected pump.
std::string PumpMonitor::resetCalibration(int pumpId) {
  {
    std::lock_guard lock(mutex);
    if (!state.calibration || state.calibration->pumpId != pumpId) {
      return "Для этого насоса нет пробы калибровки.";
    }
    if (state.calibration->pending) {
      return "Дождитесь отправки команды пробной подачи.";
    }
    state.calibration.reset();
  }
  notifyChanged();
  return {};
}

// Checks for a trial on this pump that has no recorded error.
bool PumpMonitor::hasActiveCalibration(int pumpId) const {
  const auto &trial = state.calibration;
  return trial && trial->pumpId == pumpId && trial->error.empty();
}

// Validates the request, converts its units, and publishes it to the worker.
std::string PumpMonitor::queueRotation(int pumpId, double amount, RotationDirection direction,
                                       RotationUnit unit, bool calibration) {
  if (!validPumpId(pumpId) || (direction != FORWARD && direction != REVERSE)) {
    return "Проверьте насос и направление вращения.";
  }
  if (!std::isfinite(amount) || amount <= 0) {
    return "Введите положительный объём или число оборотов.";
  }
  if (unit == RotationUnit::TURNS && (amount > MAX_TURNS || std::trunc(amount) != amount)) {
    return "Введите от 1 до " + std::to_string(MAX_TURNS) + " целых оборотов.";
  }

  RotationRequest request{static_cast<std::uint8_t>(pumpId), 0.0f, direction, calibration};
  {
    std::lock_guard lock(mutex);
    if (calibration && state.calibration) {
      return "Сначала завершите или сбросьте текущую калибровку.";
    }
    if (hasActiveCalibration(pumpId)) {
      return CALIBRATION_IN_PROGRESS;
    }
    if (const auto error = rotationError(request); !error.empty()) {
      return error;
    }
    if (state.rotation && state.rotation->pending) {
      return "Предыдущая команда ещё отправляется.";
    }

    if (unit == RotationUnit::MICROLITERS) {
      if (const auto error = configureVolumeRotation(request, amount); !error.empty()) {
        return error;
      }
    } else {
      request.degrees = static_cast<float>(amount * DEGREES_PER_TURN);
    }

    rotationRequest = request;
    state.rotation = RotationResult{request.pumpId, true, false, "Отправка команды…"};
  }
  notifyChanged();
  return {};
}

// Rounds volume to whole microsteps and records the resulting turns for calibration.
std::string PumpMonitor::configureVolumeRotation(RotationRequest &request, double amount) {
  const auto volumePerTurn = state.pumps.at(request.pumpId).settings.volumePerTurnMicroliters;
  if (!volumePerTurn) {
    return "Задайте «Объём за 1 оборот» во вкладке «Настройки насосов».";
  }
  const double turns = amount / *volumePerTurn;
  const double microsteps = std::round(turns * MICROSTEPS_PER_TURN);
  if (microsteps < 1) {
    return "Заданный объём слишком мал для одного микрошага.";
  }
  if (microsteps > MAX_TURNS * MICROSTEPS_PER_TURN) {
    return "Для заданного объёма требуется больше " + std::to_string(MAX_TURNS) + " оборотов.";
  }
  request.degrees = static_cast<float>(microsteps * DEGREES_PER_TURN / MICROSTEPS_PER_TURN);
  // The AVR truncates the pulse count, so compensate if its float
  // calculation falls below the target.
  if (request.degrees * FULL_STEPS_PER_TURN * MICROSTEP_MULTIPLIER / DEGREES_PER_TURN <
      microsteps) {
    request.degrees = std::nextafter(request.degrees, std::numeric_limits<float>::infinity());
  }
  if (request.calibration) {
    state.calibration = CalibrationTrial{
        request.pumpId, amount, *volumePerTurn, microsteps / MICROSTEPS_PER_TURN, true, {}};
  }
  return {};
}

// Checks the connection and reported limits for the requested rotation.
std::string PumpMonitor::rotationError(const RotationRequest &request) const {
  if (state.connection != Connection::CONNECTED) {
    return "Сначала подключитесь к Master.";
  }
  const auto pump = state.pumps.find(request.pumpId);
  if (pump == state.pumps.end() || pump->second.status == PUMP_DISABLE) {
    return "Насос недоступен.";
  }
  if ((pump->second.status == PUMP_BLOCKED_FORWARD && request.direction == FORWARD) ||
      (pump->second.status == PUMP_BLOCKED_REVERSE && request.direction == REVERSE)) {
    return "Движение в этом направлении заблокировано концевиком.";
  }
  return {};
}

// Waits for connection requests and owns registration, sessions, and teardown.
void PumpMonitor::run(std::stop_token stop) {
  while (!stop.stop_requested()) {
    std::string port;
    std::stop_token cancel;
    {
      std::unique_lock lock(mutex);
      if (!wake.wait(lock, stop, [this] { return state.connection != Connection::DISCONNECTED; }) ||
          stop.stop_requested()) {
        break;
      }
      port = state.port;
      if (state.connection != Connection::CONNECTING) {
        cancel = searchStop.get_token();
      }
    }

    std::string error;
    bool connected = false;
    try {
      if (cancel.stop_possible()) {
        port = searchForMaster(stop, cancel, port);
      } else {
        auto result = registerMaster(port, stop);
        if (result.status != RegistrationStatus::FOUND) {
          port.clear();
          error = std::move(result.error);
        }
      }

      {
        std::lock_guard lock(mutex);
        connected = !port.empty() && !stop.stop_requested() && !cancel.stop_requested();
        if (connected) {
          state.port = port;
          state.searchPort.clear();
          state.connection = Connection::CONNECTED;
        }
      }
      if (connected) {
        notifyChanged();
        runSession(stop);
      } else if (cancel.stop_possible()) {
        transport.logSearchEvent("CANCELLED");
      }
    } catch (const std::exception &exception) {
      if (connected) {
        transport.logConnectionLoss(port, exception.what());
      } else {
        error = exception.what();
      }
    }
    transport.close();
    if (stop.stop_requested()) {
      break;
    }

    markDisconnected(connected, cancel, std::move(error));
    notifyChanged();
  }
}

// Clears session state and invalidates work that depended on the connection.
void PumpMonitor::markDisconnected(bool connected, std::stop_token cancel, std::string error) {
  std::lock_guard lock(mutex);
  state.connection = Connection::DISCONNECTED;
  state.searchPort.clear();
  state.connectionLost = connected;
  if (!cancel.stop_requested()) {
    state.connectionError = std::move(error);
  }
  for (auto &[id, pump] : state.pumps) {
    pump.status = PUMP_DISABLE;
  }
  state.rotation.reset();
  rotationRequest.reset();
  if (auto &trial = state.calibration; trial && trial->error.empty()) {
    trial->pending = false;
    trial->error = "Во время пробы потеряна связь с Master.";
  }
}

// Probes serial ports in order and logs the outcome of each registration attempt.
std::string PumpMonitor::searchForMaster(std::stop_token stop, std::stop_token cancel,
                                         const std::string &preferredPort) {
  transport.logSearchEvent("STARTED");
  if (stop.stop_requested() || cancel.stop_requested()) {
    return {};
  }
  auto ports = SerialTransport::listMasterCandidatePorts();
  if (ports.empty()) {
    transport.logSearchEvent("NO_PORTS");
    throw std::runtime_error("Не найдены последовательные порты для автопоиска.");
  }
  const auto preferred = std::ranges::find(ports, preferredPort);
  if (preferred != ports.end()) {
    std::rotate(ports.begin(), preferred, preferred + 1);
  }

  std::string lastError;
  for (const auto &port : ports) {
    {
      std::lock_guard lock(mutex);
      if (stop.stop_requested() || cancel.stop_requested()) {
        return {};
      }
      state.searchPort = port;
    }
    notifyChanged();
    transport.logSearchEvent("CHECKING", port);
    auto result = registerMaster(port, stop, cancel);

    transport.logSearchEvent(registrationStatusName(result.status), port, result.error);

    if (result.status == RegistrationStatus::FOUND) {
      return port;
    }
    if (result.status == RegistrationStatus::CANCELLED) {
      return {};
    }
    lastError = std::move(result.error);
    transport.close();
  }
  if (stop.stop_requested() || cancel.stop_requested()) {
    return {};
  }
  transport.logSearchEvent("NOT_FOUND");
  throw std::runtime_error("Master не найден. Проверено портов: " + std::to_string(ports.size()) +
                           ". Последний порт (" + ports.back() + "): " + lastError);
}

// Maps each registration outcome to the existing search log status.
std::string_view PumpMonitor::registrationStatusName(RegistrationStatus status) {
  using enum RegistrationStatus;
  switch (status) {
  case FOUND:
    return "FOUND";
  case TIMEOUT:
    return "TIMEOUT";
  case OPEN_ERROR:
    return "OPEN_ERROR";
  case UART_ERROR:
    return "UART_ERROR";
  case CANCELLED:
    return "CANCELLED";
  }
  return {};
}

// Sends registration and waits for the corresponding master reply.
PumpMonitor::RegistrationResult
PumpMonitor::registerMaster(const std::string &port, std::stop_token stop, std::stop_token cancel) {
  using enum RegistrationStatus;
  if (stop.stop_requested() || cancel.stop_requested()) {
    return {CANCELLED, {}};
  }
  auto failure = OPEN_ERROR;
  try {
    transport.open(port, baudRate);
    if (stop.stop_requested() || cancel.stop_requested()) {
      return {CANCELLED, {}};
    }
    failure = UART_ERROR;
    transport.send(uartDataMessage(UART_MASTER_ADDRESS, UART_MASTER_REGISTRATION));

    const auto deadline = std::chrono::steady_clock::now() + REGISTRATION_TIMEOUT;
    while (!stop.stop_requested() && !cancel.stop_requested()) {
      if (std::chrono::steady_clock::now() >= deadline) {
        return {TIMEOUT, "Master не ответил на регистрацию."};
      }
      const auto message = transport.receive();
      if (message && isMasterMessage(*message, UART_MASTER_RESPONSE)) {
        return {FOUND, {}};
      }
    }
  } catch (const std::exception &exception) {
    return {failure, exception.what()};
  }
  return {CANCELLED, {}};
}

// Polls the master and processes both received frames and pending rotations.
void PumpMonitor::runSession(std::stop_token stop) {
  using Clock = std::chrono::steady_clock;
  auto nextPoll = Clock::now();
  unsigned unansweredRequests = 0;
  while (!stop.stop_requested()) {
    if (const auto message = transport.receive()) {
      if (isMasterMessage(*message, UART_RESPONSE)) {
        unansweredRequests = 0;
      } else {
        handleStatus(*message);
      }
    }
    if (stop.stop_requested()) {
      break;
    }
    if (Clock::now() >= nextPoll) {
      if (unansweredRequests > MAX_TOLERATED_MASTER_MISSES) {
        throw std::runtime_error("Master не ответил на UART_REQUEST. Запросов без ответа: " +
                                 std::to_string(unansweredRequests));
      }
      transport.send(uartDataMessage(UART_MASTER_ADDRESS, UART_REQUEST));
      ++unansweredRequests;
      nextPoll = Clock::now() + MASTER_POLL_INTERVAL;
    }
    sendPendingRotation();
  }
}

// Updates one pump and invalidates its calibration when a fault interrupts it.
void PumpMonitor::handleStatus(const UartFrame &message) {
  if (!validPumpId(message.deviceId)) {
    return;
  }
  if (message.messageType == UART_DATA && message.size == UART_COMMAND_ERROR_LENGTH &&
      message.data[UART_TYPE_OFFSET] == UART_CAN_COMMAND_ERROR) {
    handlePumpCommandError(message);
    return;
  }
  if (!isStatusMessage(message)) {
    return;
  }

  const auto status = pumpStatus(message.data[UART_TYPE_OFFSET]);
  if (!status) {
    return;
  }

  {
    std::lock_guard lock(mutex);
    const auto [pump, added] = state.pumps.try_emplace(message.deviceId);
    if (!added && pump->second.status == *status) {
      return;
    }
    pump->second.status = *status;
    if (hasActiveCalibration(message.deviceId) && !state.calibration->pending) {
      if (*status == PUMP_DISABLE && state.calibration->error.empty()) {
        state.calibration->error = "Во время пробы потеряна связь с насосом.";
      } else if (*status == PUMP_BLOCKED_FORWARD) {
        state.calibration->error = "Во время пробы сработал передний концевик.";
      }
    }
  }
  notifyChanged();
}

// Associates a command failure with the dispatched rotation and its calibration trial.
void PumpMonitor::handlePumpCommandError(const UartFrame &message) {
  const char *error = pumpCommandErrorText(message.data[UART_COMMAND_ERROR_RESULT_OFFSET]);
  {
    std::lock_guard lock(mutex);
    if (state.rotation && state.rotation->pumpId == message.deviceId && !state.rotation->pending &&
        message.data[UART_COMMAND_ERROR_TYPE_OFFSET] != STOP_EXECUTION) {
      state.rotation->error = true;
      state.rotation->message = error;
      if (hasActiveCalibration(message.deviceId) && !state.calibration->pending) {
        state.calibration->error = error;
      }
    }
  }
  notifyChanged();
}

// Claims a queued rotation, rechecks it, and publishes the dispatch result.
void PumpMonitor::sendPendingRotation() {
  RotationRequest request;
  std::string error;
  {
    std::lock_guard lock(mutex);
    if (!rotationRequest) {
      return;
    }
    request = *rotationRequest;
    rotationRequest.reset();
    error = rotationError(request);
  }

  if (error.empty()) {
    sendRotationFrames(request);
  }

  {
    std::lock_guard lock(mutex);
    if (request.calibration) {
      state.calibration->pending = false;
      state.calibration->error = error;
    }
    state.rotation = RotationResult{request.pumpId, false, !error.empty(),
                                    error.empty() ? "Команда отправлена." : std::move(error)};
  }
  notifyChanged();
}

// Sends clear, rotate, and start in order. The master waits for each pump
// acknowledgment before forwarding the next command.
void PumpMonitor::sendRotationFrames(const RotationRequest &request) {
  transport.send(uartDataMessage(request.pumpId, UART_CLEAR_DATA_BUFFER));
  transport.send(
      uartRotationMessage(request.pumpId, request.direction, request.degrees, MANUAL_RPM));
  transport.send(uartDataMessage(request.pumpId, UART_START_EXECUTION));
}
