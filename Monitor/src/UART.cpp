#include "UART.hpp"

#include "CANProtocol.h"

#include <algorithm>
#include <bit>
#include <chrono>
#include <format>
#include <iostream>
#include <limits>
#include <stdexcept>

namespace {
// Serial read and write timeout in milliseconds for the transport.
constexpr std::uint32_t SERIAL_TIMEOUT_MS = 25;

static_assert(sizeof(UartFrame) == UART_FRAME_LENGTH);
static_assert(sizeof(float) == 4 && std::numeric_limits<float>::is_iec559);

// Formats the current UTC time for transport log entries.
std::string logTimestamp() {
  const auto now = std::chrono::floor<std::chrono::milliseconds>(std::chrono::system_clock::now());
  return std::format("{:%FT%T}Z", now);
}

// Names the UART rotation payload when its shape is recognized.
std::string_view operationName(const UartFrame &frame) {
  return frame.size == UART_ROTATION_LENGTH && frame.data[UART_OPERATION_OFFSET] == ROTATION
             ? "ROTATION"
             : "PUMP_OPERATION";
}

// Names the general command carried by a validated UART payload.
std::string_view generalCommandName(std::uint8_t type) {
  switch (type) {
  case UART_GENERAL_START:
    return "GENERAL_START";
  case UART_GENERAL_STOP:
    return "GENERAL_STOP";
  default:
    return "UNKNOWN_COMMAND";
  }
}

// Names the payload type for the transport log.
std::string_view messageName(const UartFrame &message) {
  if (message.size < 1 || message.size > sizeof(message.data)) {
    return "INVALID_SIZE";
  }

  if (message.messageType == UART_GENERAL_COMMAND) {
    return generalCommandName(message.data[UART_TYPE_OFFSET]);
  }
  if (message.messageType != UART_DATA) {
    return "UNKNOWN_MESSAGE_TYPE";
  }
  switch (message.data[UART_TYPE_OFFSET]) {
  case UART_MASTER_REGISTRATION:
    return "MASTER_REGISTRATION";
  case UART_MASTER_RESPONSE:
    return "MASTER_RESPONSE";
  case UART_REQUEST:
    return "UART_REQUEST";
  case UART_RESPONSE:
    return "UART_RESPONSE";
  case UART_DEVICE_ONLINE:
    return "DEVICE_ONLINE";
  case UART_DEVICE_OFFLINE:
    return "DEVICE_OFFLINE";
  case UART_FORWARD_LOCK_REACHED:
    return "FORWARD_LOCK_REACHED";
  case UART_FORWARD_LOCK_RELEASED:
    return "FORWARD_LOCK_RELEASED";
  case UART_REVERSE_LOCK_REACHED:
    return "REVERSE_LOCK_REACHED";
  case UART_REVERSE_LOCK_RELEASED:
    return "REVERSE_LOCK_RELEASED";
  case UART_CLEAR_DATA_BUFFER:
    return "CLEAR_DATA_BUFFER";
  case UART_START_EXECUTION:
    return "START_EXECUTION";
  case UART_CAN_COMMAND_ERROR:
    return "CAN_COMMAND_ERROR";
  case UART_PUMP_OPERATION:
    return operationName(message);
  default:
    return "UNKNOWN_DATA";
  }
}
} // namespace

// Initializes a one-byte data payload and zeroes its padding.
UartFrame uartDataMessage(std::uint8_t deviceId, UartDataType type) {
  return {UART_DATA, deviceId, 1, {static_cast<std::uint8_t>(type)}};
}

// Builds the addressed operation payload with the angle in little-endian order.
UartFrame uartRotationMessage(std::uint8_t deviceId, RotationDirection direction, float degrees,
                              std::uint8_t rpm) {
  UartFrame frame = uartDataMessage(deviceId, UART_PUMP_OPERATION);
  frame.size = UART_ROTATION_LENGTH;
  frame.data[UART_OPERATION_OFFSET] = ROTATION;
  frame.data[UART_ROTATION_DIRECTION_OFFSET] = static_cast<std::uint8_t>(direction);
  writeWireU32(&frame.data[UART_ROTATION_ANGLE_OFFSET], std::bit_cast<std::uint32_t>(degrees));
  frame.data[UART_ROTATION_RPM_OFFSET] = rpm;
  return frame;
}

// Filters supported port names, then sorts and deduplicates the list.
std::vector<std::string> SerialTransport::listMasterCandidatePorts() {
  std::vector<std::string> ports;
  for (const auto &info : serial::list_ports()) {
#if defined(__linux__)
    if (!info.port.starts_with("/dev/ttyUSB") && !info.port.starts_with("/dev/ttyACM")) {
      continue;
    }
#endif
    ports.push_back(info.port);
  }
  std::ranges::sort(ports);
  const auto duplicates = std::ranges::unique(ports);
  ports.erase(duplicates.begin(), duplicates.end());
  return ports;
}

// Lazily opens the append-only transport log.
void SerialTransport::openLog() {
  if (log.is_open()) {
    return;
  }
  log.open("monitor.log", std::ios::app);
  if (!log.is_open()) {
    throw std::runtime_error("Не удалось открыть monitor.log");
  }
}

// Applies the serial timeout and starts with a clean receive buffer.
void SerialTransport::open(const std::string &portName, std::uint32_t baudRate) {
  openLog();
  port.setPort(portName);
  port.setBaudrate(baudRate);
  auto timeout = serial::Timeout::simpleTimeout(SERIAL_TIMEOUT_MS);
  port.setTimeout(timeout);
  port.open();
  port.flushInput();
}

// Resets the port, log, and partial-frame state after each session.
void SerialTransport::close() noexcept {
  try {
    if (port.isOpen()) {
      port.close();
    }
  } catch (const std::exception &error) {
    std::cerr << "UART close: " << error.what() << '\n';
  }
  if (log.is_open()) {
    log.close();
  }
  received = 0;
}

// Writes the fixed wire layout and logs any partial transmission.
void SerialTransport::send(const UartFrame &message) {
  const auto bytes = std::bit_cast<decltype(incoming)>(message);
  const auto written = port.write(bytes.data(), bytes.size());
  if (written != bytes.size()) {
    logFrame("TX_PARTIAL", message, std::span{bytes}.first(written));
    throw std::runtime_error("UART-кадр отправлен не полностью");
  }
  logFrame("TX", message, bytes);
}

// Accumulates bytes into one frame and checks its category and payload size.
std::optional<UartFrame> SerialTransport::receive() {
  received += port.read(incoming.data() + received, incoming.size() - received);
  if (received != incoming.size()) {
    return std::nullopt;
  }
  received = 0;
  const auto message = std::bit_cast<UartFrame>(incoming);
  logFrame("RX", message, incoming);
  if ((message.messageType != UART_DATA && message.messageType != UART_GENERAL_COMMAND) ||
      message.size < 1 || message.size > sizeof(message.data)) {
    throw std::runtime_error("Некорректный UART-кадр. Подключитесь к Master заново.");
  }
  return message;
}

// Records a registration probe event under SEARCH.
void SerialTransport::logSearchEvent(std::string_view status, std::string_view port,
                                     std::string_view detail) {
  logEvent("SEARCH", status, port, detail);
}

// Records a lost established session, falling back to stderr if logging fails.
void SerialTransport::logConnectionLoss(std::string_view port, std::string_view detail) noexcept {
  try {
    logEvent("CONNECTION", "LOST", port, detail);
  } catch (const std::exception &error) {
    std::cerr << "UART connection lost on " << port << ": " << detail << " (" << error.what()
              << ")\n";
  }
}

// Writes an event with optional port and error detail.
void SerialTransport::logEvent(std::string_view event, std::string_view status,
                               std::string_view port, std::string_view detail) {
  openLog();
  log << logTimestamp() << ' ' << event;
  if (!port.empty()) {
    log << std::format(" port={:?}", port);
  }
  log << " status=" << status;
  if (!detail.empty()) {
    log << std::format(" detail={:?}", detail);
  }
  finishLogLine();
}

// Formats the decoded fields and then writes each observed byte in hexadecimal.
void SerialTransport::logFrame(std::string_view direction, const UartFrame &message,
                               std::span<const std::uint8_t> bytes) {
  log << logTimestamp()
      << std::format(" {} {} pump_id={} size={} bytes=", direction, messageName(message),
                     message.deviceId, message.size);
  for (const auto byte : bytes) {
    log << std::format(" {:02X}", byte);
  }
  finishLogLine();
}

// Flushes the log so write failures surface during the current event.
void SerialTransport::finishLogLine() {
  log << '\n' << std::flush;
  if (!log) {
    throw std::runtime_error("Не удалось записать событие в monitor.log");
  }
}
