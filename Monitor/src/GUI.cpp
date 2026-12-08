#include "GUI.hpp"

#include <nlohmann/json.hpp>

#include <utility>

namespace {
using nlohmann::json;

// Wraps a Monitor error in the reply shape used by JavaScript.
std::string reply(const std::string &error) { return json{{"error", error}}.dump(); }

// Serializes the settings shared by the live snapshot and configuration file.
json pumpSettingsJson(int id, const PumpMonitor::PumpSettings &settings) {
  return {{"id", id},
          {"name", settings.name},
          {"volumePerTurnMicroliters", settings.volumePerTurnMicroliters
                                           ? json(*settings.volumePerTurnMicroliters)
                                           : json(nullptr)}};
}

// Exports persistent settings with their configuration version.
json pumpConfiguration(const PumpMonitor::Snapshot &state) {
  auto pumps = json::array();
  for (const auto &[id, pump] : state.pumps) {
    pumps.push_back(pumpSettingsJson(id, pump.settings));
  }
  return {{"version", 1}, {"pumps", std::move(pumps)}};
}

#if defined(WEBVIEW_GTK)
// Replaces the selected file and returns the operating system error, if any.
std::string writePumpConfiguration(GFile *file, const PumpMonitor::Snapshot &state) {
  const std::string contents = pumpConfiguration(state).dump(2) + '\n';
  g_autoptr(GError) error = nullptr;
  if (file && g_file_replace_contents(file, contents.data(), contents.size(), nullptr, FALSE,
                                      G_FILE_CREATE_NONE, nullptr, nullptr, &error)) {
    return {};
  }
  std::string message = "Не удалось сохранить конфигурацию.";
  if (error) {
    message += " ";
    message += error->message;
  }
  return message;
}
#endif

// Returns an integer ID within the supported pump range.
std::optional<int> pumpIdFromJson(const json &id) {
  if (!id.is_number_integer() || id.get<double>() < PumpMonitor::MIN_PUMP_ID ||
      id.get<double>() > PumpMonitor::MAX_PUMP_ID) {
    return std::nullopt;
  }
  return id.get<int>();
}

// Reads the stored pump name and its optional volume per turn.
std::optional<PumpMonitor::PumpSettings> pumpSettingsFromJson(const json &pump) {
  const auto &name = pump.at("name");
  const auto &volume = pump.at("volumePerTurnMicroliters");
  if (!name.is_string() || !(volume.is_null() || volume.is_number())) {
    return std::nullopt;
  }
  return PumpMonitor::PumpSettings{name.get<std::string>(),
                                   volume.is_null() ? std::nullopt
                                                    : std::optional(volume.get<double>())};
}

// Checks the file version and duplicate IDs before applying the settings.
std::string importPumpConfiguration(PumpMonitor &monitor, const json &config) {
  const auto &version = config.at("version");
  const auto &pumps = config.at("pumps");
  if (!version.is_number_integer() || version != 1 || !pumps.is_array()) {
    return "Ожидается JSON-конфигурация насосов версии 1.";
  }

  std::map<int, PumpMonitor::PumpSettings> settings;
  for (const auto &entry : pumps) {
    const auto id = pumpIdFromJson(entry.at("id"));
    auto pump = pumpSettingsFromJson(entry);
    if (!id || !pump) {
      return "Проверьте номера, названия и объёмы насосов в файле.";
    }
    if (!settings.try_emplace(*id, std::move(*pump)).second) {
      return "В файле повторяется насос №" + std::to_string(*id) + ".";
    }
  }
  return monitor.importPumpSettings(std::move(settings));
}

// Maps the worker connection state to its JavaScript value.
const char *connectionName(PumpMonitor::Connection connection) {
  using enum PumpMonitor::Connection;
  switch (connection) {
  case CONNECTING:
    return "connecting";
  case SEARCHING:
    return "searching";
  case CANCELLING_SEARCH:
    return "cancellingSearch";
  case CONNECTED:
    return "connected";
  case DISCONNECTED:
  default:
    return "disconnected";
  }
}

// Maps availability and limit states to the JavaScript pump status.
const char *pumpStatusName(PumpState status) {
  switch (status) {
  case PUMP_ENABLE:
    return "online";
  case PUMP_BLOCKED_FORWARD:
    return "forwardLocked";
  case PUMP_BLOCKED_REVERSE:
    return "reverseLocked";
  case PUMP_DISABLE:
  default:
    return "offline";
  }
}

// Builds the state object consumed by the JavaScript renderer.
json snapshotJson(const PumpMonitor::Snapshot &state) {
  auto pumps = json::array();
  for (const auto &[id, pump] : state.pumps) {
    auto entry = pumpSettingsJson(id, pump.settings);
    entry["status"] = pumpStatusName(pump.status);
    pumps.push_back(std::move(entry));
  }

  json rotation = nullptr;
  if (state.rotation) {
    rotation = {{"pumpId", state.rotation->pumpId},
                {"pending", state.rotation->pending},
                {"error", state.rotation->error},
                {"message", state.rotation->message}};
  }

  json calibration = nullptr;
  if (const auto &trial = state.calibration) {
    calibration = {{"pumpId", trial->pumpId},
                   {"targetVolume", trial->targetVolume},
                   {"initialVolumePerTurn", trial->initialVolumePerTurn},
                   {"turns", trial->turns},
                   {"pending", trial->pending},
                   {"error", trial->error}};
  }

  return {{"connection", connectionName(state.connection)},
          {"port", state.port},
          {"searchPort", state.searchPort},
          {"connectionLost", state.connectionLost},
          {"connectionError", state.connectionError},
          {"pumps", std::move(pumps)},
          {"rotation", std::move(rotation)},
          {"maxTurns", PumpMonitor::MAX_TURNS},
          {"calibration", std::move(calibration)},
          {"microstepsPerTurn", PumpMonitor::MICROSTEPS_PER_TURN},
          {"minPumpId", PumpMonitor::MIN_PUMP_ID},
          {"maxPumpId", PumpMonitor::MAX_PUMP_ID}};
}

// Reads the selected serial port and requests a connection.
std::string connectMasterFromJson(PumpMonitor &monitor, const std::string &args) {
  try {
    return reply(monitor.connect(json::parse(args).at(0).get<std::string>()));
  } catch (const json::exception &) {
    return reply("Проверьте путь к последовательному порту.");
  }
}

// Validates the JavaScript rotation request and queues its selected units.
std::string rotatePumpFromJson(PumpMonitor &monitor, const std::string &args) {
  try {
    const auto request = json::parse(args).at(0);
    const auto id = pumpIdFromJson(request.at("id"));
    const auto direction = request.at("direction").get<std::string>();
    const bool byVolume = request.contains("volumeMicroliters");
    if (!id || byVolume == request.contains("turns") ||
        (direction != "forward" && direction != "reverse")) {
      return reply("Проверьте насос, величину и направление вращения.");
    }
    const auto &amount = request.at(byVolume ? "volumeMicroliters" : "turns");
    if (!(byVolume ? amount.is_number() : amount.is_number_integer())) {
      return reply("Введите корректный объём или целое число оборотов.");
    }
    using enum PumpMonitor::RotationUnit;
    return reply(monitor.rotate(*id, amount.get<double>(),
                                direction == "forward" ? FORWARD : REVERSE,
                                byVolume ? MICROLITERS : TURNS));
  } catch (const json::exception &) {
    return reply("Некорректные параметры вращения.");
  }
}

// Reads the target volume and starts a calibration trial.
std::string startCalibrationFromJson(PumpMonitor &monitor, const std::string &args) {
  try {
    const auto params = json::parse(args);
    const auto id = pumpIdFromJson(params.at(0));
    const auto &volume = params.at(1);
    if (id && volume.is_number()) {
      return reply(monitor.startCalibration(*id, volume.get<double>()));
    }
  } catch (const json::exception &) {
  }
  return reply("Проверьте номер насоса и пробный объём.");
}

// Reads the measured volume and applies the calibration trial.
std::string applyCalibrationFromJson(PumpMonitor &monitor, const std::string &args) {
  try {
    const auto params = json::parse(args);
    const auto id = pumpIdFromJson(params.at(0));
    const auto &volume = params.at(1);
    if (id && volume.is_number()) {
      return reply(monitor.applyCalibration(*id, volume.get<double>()));
    }
  } catch (const json::exception &) {
  }
  return reply("Проверьте номер насоса и измеренный объём.");
}

// Reads the pump ID and clears its calibration trial.
std::string resetCalibrationFromJson(PumpMonitor &monitor, const std::string &args) {
  try {
    if (const auto id = pumpIdFromJson(json::parse(args).at(0))) {
      return reply(monitor.resetCalibration(*id));
    }
  } catch (const json::exception &) {
  }
  return reply("Проверьте номер насоса.");
}

// Validates the requested ID and adds an offline pump.
std::string addPumpFromJson(PumpMonitor &monitor, const std::string &args) {
  try {
    const auto id = pumpIdFromJson(json::parse(args).at(0));
    if (id) {
      return reply(monitor.addPump(*id));
    }
  } catch (const json::exception &) {
  }
  return reply("Введите целый номер насоса от 3 до 255.");
}

// Reads the edited settings and applies them to one pump.
std::string updatePumpSettingsFromJson(PumpMonitor &monitor, const std::string &args) {
  try {
    const auto request = json::parse(args).at(0);
    const auto id = pumpIdFromJson(request.at("id"));
    auto settings = pumpSettingsFromJson(request);
    if (id && settings) {
      return reply(monitor.updatePumpSettings(*id, std::move(*settings)));
    }
  } catch (const json::exception &) {
  }
  return reply("Проверьте номер, название и объём насоса.");
}

// Parses the uploaded configuration and imports all pump settings.
std::string loadPumpConfigurationFromJson(PumpMonitor &monitor, const std::string &args) {
  try {
    const auto contents = json::parse(args).at(0).get<std::string>();
    return reply(importPumpConfiguration(monitor, json::parse(contents)));
  } catch (const json::exception &) {
    return reply("Не удалось прочитать JSON-конфигурацию. Проверьте формат файла.");
  }
}
} // namespace

// Creates the window and registers the worker callback that publishes updates.
GUI::GUI(std::string defaultPort, std::uint32_t baudRate)
    : monitor(std::move(defaultPort), baudRate, [this] { publishState(); }) {
  window.set_title("Pump System Monitor");
  window.set_size(900, 580, WEBVIEW_HINT_NONE);
}

// Stops the worker before invalidating callbacks and closing any active dialog.
GUI::~GUI() {
  monitor.stop();
  updatesActive.reset();
#if defined(WEBVIEW_GTK)
  if (saveDialog) {
    gtk_native_dialog_destroy(saveDialog);
    g_object_unref(saveDialog);
  }
#endif
}

// Connects each JavaScript binding to its handler while the GUI is alive.
void GUI::registerCallbacks() {
  const std::weak_ptr active = updatesActive;
  window.bind("getMonitorState", [this, active](const std::string &) {
    if (active.expired()) {
      return std::string{};
    }
    return snapshotJson(monitor.snapshot()).dump(-1, ' ', false, json::error_handler_t::replace);
  });
  window.bind("connectMaster", [this, active](const std::string &args) {
    if (active.expired()) {
      return std::string{};
    }
    return connectMasterFromJson(monitor, args);
  });
  window.bind("findMaster", [this, active](const std::string &) {
    if (active.expired()) {
      return std::string{};
    }
    return reply(monitor.findMaster());
  });
  window.bind("cancelMasterSearch", [this, active](const std::string &) {
    if (active.expired()) {
      return std::string{};
    }
    monitor.cancelMasterSearch();
    return reply("");
  });
  window.bind("rotatePump", [this, active](const std::string &args) {
    if (active.expired()) {
      return std::string{};
    }
    return rotatePumpFromJson(monitor, args);
  });
  window.bind("startCalibration", [this, active](const std::string &args) {
    if (active.expired()) {
      return std::string{};
    }
    return startCalibrationFromJson(monitor, args);
  });
  window.bind("applyCalibration", [this, active](const std::string &args) {
    if (active.expired()) {
      return std::string{};
    }
    return applyCalibrationFromJson(monitor, args);
  });
  window.bind("resetCalibration", [this, active](const std::string &args) {
    if (active.expired()) {
      return std::string{};
    }
    return resetCalibrationFromJson(monitor, args);
  });
  window.bind("addPump", [this, active](const std::string &args) {
    if (active.expired()) {
      return std::string{};
    }
    return addPumpFromJson(monitor, args);
  });
  window.bind("updatePumpSettings", [this, active](const std::string &args) {
    if (active.expired()) {
      return std::string{};
    }
    return updatePumpSettingsFromJson(monitor, args);
  });
  window.bind("loadPumpConfiguration", [this, active](const std::string &args) {
    if (active.expired()) {
      return std::string{};
    }
    return loadPumpConfigurationFromJson(monitor, args);
  });
#if defined(WEBVIEW_GTK)
  window.bind(
      "savePumpConfiguration",
      [this, active](std::string id, std::string, void *) {
        if (!active.expired()) {
          savePumpConfiguration(std::move(id));
        }
      },
      nullptr);
#else
  window.bind("savePumpConfiguration", [this, active](const std::string &) {
    if (active.expired()) {
      return std::string{};
    }
    return json{{"configuration", pumpConfiguration(monitor.snapshot())}}.dump();
  });
#endif
}

#if defined(WEBVIEW_GTK)
// Shows one GTK save dialog and retains its JavaScript request until response.
void GUI::savePumpConfiguration(std::string requestId) {
  if (saveDialog) {
    window.resolve(requestId, 0, reply("Диалог сохранения уже открыт."));
    return;
  }

  auto *dialog = gtk_file_chooser_native_new("Сохранить настройки насосов",
                                             GTK_WINDOW(window.window().value()),
                                             GTK_FILE_CHOOSER_ACTION_SAVE, "Сохранить", "Отмена");
  gtk_file_chooser_set_current_name(GTK_FILE_CHOOSER(dialog), "pumps.json");
#if GTK_MAJOR_VERSION < 4
  gtk_file_chooser_set_do_overwrite_confirmation(GTK_FILE_CHOOSER(dialog), TRUE);
#endif
  saveDialog = GTK_NATIVE_DIALOG(dialog);
  saveRequestId = std::move(requestId);
  g_signal_connect(saveDialog, "response",
                   G_CALLBACK(+[](GtkNativeDialog *, int response, gpointer data) {
                     static_cast<GUI *>(data)->finishSavingPumpConfiguration(response);
                   }),
                   this);
  gtk_native_dialog_set_modal(saveDialog, TRUE);
  gtk_native_dialog_show(saveDialog);
}

// Saves the current settings on acceptance and resolves the pending request.
void GUI::finishSavingPumpConfiguration(int response) {
  const bool cancelled = response != GTK_RESPONSE_ACCEPT;
  std::string error;
  if (!cancelled) {
    g_autoptr(GFile) file = gtk_file_chooser_get_file(GTK_FILE_CHOOSER(saveDialog));
    error = writePumpConfiguration(file, monitor.snapshot());
  }

  gtk_native_dialog_destroy(saveDialog);
  g_object_unref(std::exchange(saveDialog, nullptr));
  window.resolve(saveRequestId, 0, json{{"error", error}, {"cancelled", cancelled}}.dump());
}
#endif

// Schedules the snapshot render on the webview thread.
void GUI::publishState() {
  // Webview may drain queued callbacks while destroying the native window.
  window.dispatch([this, active = std::weak_ptr(updatesActive)] {
    if (!active.expired()) {
      const auto state = snapshotJson(monitor.snapshot());
      window.eval("window.renderMonitor?.(" +
                  state.dump(-1, ' ', false, json::error_handler_t::replace) + ")");
    }
  });
}

// Installs callbacks before loading the page and starting the event loop.
void GUI::run() {
  registerCallbacks();
  window.navigate(HTML_FILE);
  window.run();
}
