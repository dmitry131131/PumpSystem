#include "OperationBuffer.hpp"

// Copies the operation into the write slot and advances the tail.
bool OperationBuffer::push(const PumpOperation &operation) {
  if (isFull()) {
    return false;
  }

  operations[tail] = operation;
  tail = (tail + 1) % CAPACITY;
  count++;

  return true;
}

// Exposes the read slot while leaving its index and count unchanged.
PumpOperation *OperationBuffer::peek() {
  if (isEmpty()) {
    return nullptr;
  }

  return &operations[head];
}

// Advances the read index without touching the write index.
void OperationBuffer::pop() {
  if (isEmpty()) {
    return;
  }

  head = (head + 1) % CAPACITY;
  count--;
}

// Resets both indices and marks the buffer empty.
void OperationBuffer::clear() {
  head = 0;
  tail = 0;
  count = 0;
}
