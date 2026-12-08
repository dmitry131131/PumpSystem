#include "OperationBuffer.hpp"

// Copy the operation into the write slot and advance the tail.
bool OperationBuffer::push(const PumpOperation &operation) {
  if (isFull()) {
    return false;
  }

  operations[tail] = operation;
  tail = (tail + 1) % CAPACITY;
  count++;

  return true;
}

// Expose the read slot while leaving its index and count unchanged.
PumpOperation *OperationBuffer::peek() {
  if (isEmpty()) {
    return nullptr;
  }

  return &operations[head];
}

// Advance the read index without touching the write index.
void OperationBuffer::pop() {
  if (isEmpty()) {
    return;
  }

  head = (head + 1) % CAPACITY;
  count--;
}

// Reset both indices and mark the buffer empty.
void OperationBuffer::clear() {
  head = 0;
  tail = 0;
  count = 0;
}
