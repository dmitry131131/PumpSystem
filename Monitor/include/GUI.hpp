#pragma once

#include <memory>

#include "PumpMonitor.hpp"
#include "webview/webview.h"

// Hosts the Monitor web interface and connects it to PumpMonitor.
class GUI final {
public:
  // Creates the window and initializes the monitor with the default port and
  // baud rate.
  GUI(std::string defaultPort, std::uint32_t baudRate);

  // Stops the monitor and invalidates queued updates before the window is
  // destroyed.
  ~GUI();

  // Loads the interface and runs the window event loop.
  void run();

private:
  // Binds JavaScript calls to native Monitor operations.
  void registerCallbacks();

  // Queues a fresh monitor snapshot for rendering on the UI thread.
  void publishState();

#if defined(WEBVIEW_GTK)
  // Opens the native save dialog for a configuration export request.
  void savePumpConfiguration(std::string requestId);

  // Writes the configuration if the user accepts and resolves the JavaScript
  // request.
  void finishSavingPumpConfiguration(int response);
  GtkNativeDialog *saveDialog = nullptr; // Owned dialog for the active export, if any.
  std::string saveRequestId;             // JavaScript request resolved after the dialog closes.
#endif

  webview::webview window{false, nullptr}; // Owns the native window and event loop.
  // Lifetime token shared by queued callbacks and invalidated before window teardown.
  std::shared_ptr<int> updatesActive = std::make_shared<int>(0);

  PumpMonitor monitor; // Worker-backed application state exposed to the window.
};
