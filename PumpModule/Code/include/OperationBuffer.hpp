#pragma once

#include "BusConnectionConfig.h"

// Fixed-capacity ring buffer of operations awaiting execution on the pump.
class OperationBuffer {
private:
  // Maximum number of operations held without dynamic allocation.
  static constexpr unsigned CAPACITY = 32;

  PumpOperation operations[CAPACITY]; // Storage for queued operations.

  unsigned head = 0;  // Index of the next operation to execute.
  unsigned tail = 0;  // Index of the next available slot.
  unsigned count = 0; // Number of queued operations.

public:
  // Appends an operation. Returns false if the buffer is full.
  bool push(const PumpOperation &operation);

  // Returns the next operation without removing it, or nullptr if empty.
  PumpOperation *peek();

  // Removes the next operation if any is queued.
  void pop();

  // Returns whether there is no pending operation.
  bool isEmpty() const { return count == 0; }

  // Returns whether there is no free slot.
  bool isFull() const { return count == CAPACITY; }

  // Returns the current number of queued operations.
  unsigned size() const { return count; }

  // Discards all queued operations.
  void clear();
};
