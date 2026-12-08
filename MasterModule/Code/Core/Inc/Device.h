#ifndef DEVICE_H
#define DEVICE_H

#include <stdbool.h>
#include <stdint.h>

#include "BusConnectionConfig.h"

// Device categories reserved for the master registry.
enum DeviceType { PUMP, TEMPERATURE_CONTROLLER };
// Maximum number of queued CAN requests per pump, excluding the in-flight slot.
enum { PUMP_COMMAND_CAPACITY = 32 };

// Stores a pending CAN request. The encoder adds the target, sequence,
// session information, and CRC when building the frame.
struct PumpCommand {
  uint8_t type;          // CAN message code, or zero for an empty in-flight slot.
  uint8_t parameters[5]; // Encoded operation parameters, unused for control commands.
};

// The master's record for one pump and its independent CAN session.
struct Pump {
  unsigned id;          // Pump's CAN address.
  enum PumpState state; // Latest availability and limit state.
  int monitorNotified;  // Set once Monitor's TX queue contains this state.

  // Registration and presence checks.
  uint32_t session;                 // Session token reported by the pump.
  bool registrationReplyPending;    // Registration reply still needs transmission.
  bool needsNewSession;             // Blocks normal commands until the pump re-registers.
  uint32_t lastAttendanceRequestMs; // HAL tick at the last presence check.
  uint8_t attendanceSeq;            // Sequence number of the latest presence check.
  bool awaitingAttendance;          // The latest presence check has no reply yet.

  // Pending and in-flight commands.
  struct PumpCommand commands[PUMP_COMMAND_CAPACITY]; // Per-pump ring buffer.
  uint8_t commandHead;                                // Index of the next queued command.
  uint8_t commandCount;                               // Number of commands waiting in the ring.
  struct PumpCommand inFlight; // Command awaiting acknowledgment or its first send.
  uint32_t lastCommandSendMs;  // HAL tick when the most recent attempt started.
  uint8_t commandSeq;          // Sequence number reused across attempts.
  uint8_t nextSeq;             // Sequence number to assign to the next command.
  uint8_t attempts;            // Number of attempts sent for the current command.

  // Recovery and error reporting.
  uint8_t failedCommand; // CAN message code associated with commandError.
  uint8_t commandError;  // CanCommandResult awaiting delivery to Monitor.
  bool requireClear;     // Requires Monitor to request a queue clear before normal commands.
};

// Owns the master's registry storage.
struct PumpList {
  struct Pump *entries; // Heap allocation holding the registered pumps.
  unsigned capacity;    // Number of slots in the allocation.
  unsigned size;        // Number of populated slots.
};

// Allocates space for capacity pumps. Returns zero on success or -1.
int initPumpList(struct PumpList *list, unsigned capacity);

// Frees the registry storage and resets its size and capacity.
int freePumpList(struct PumpList *list);

// Returns the registered pump with this address, or NULL if unknown.
struct Pump *findPump(struct PumpList *list, unsigned pumpId);

// Appends a pump. Returns the new registry size or zero when full.
int addPump(struct PumpList *list, struct Pump pump);

#endif
