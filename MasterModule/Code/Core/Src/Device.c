#include "Device.h"

#include <assert.h>
#include <stdlib.h>

// Allocate and zero the fixed-capacity registry.
int initPumpList(struct PumpList *list, unsigned capacity) {
  assert(list);

  list->entries = calloc(capacity, sizeof(*list->entries));
  if (!list->entries) {
    return -1;
  }

  list->capacity = capacity;
  list->size = 0;
  return 0;
}

// Release the entries and mark the registry empty.
int freePumpList(struct PumpList *list) {
  assert(list);

  free(list->entries);
  list->capacity = 0;
  list->size = 0;
  return 0;
}

// Scan the populated slots for a pump with the requested address.
struct Pump *findPump(struct PumpList *list, unsigned pumpId) {
  assert(list);

  for (size_t i = 0; i < list->size; ++i) {
    if (list->entries[i].id == pumpId) {
      return &list->entries[i];
    }
  }
  return NULL;
}

// Copy the pump into the next available slot.
int addPump(struct PumpList *list, struct Pump pump) {
  assert(list);

  if (list->size >= list->capacity) {
    return 0;
  }
  list->entries[list->size] = pump;
  return ++list->size;
}
