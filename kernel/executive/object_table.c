// SPDX-License-Identifier: MIT
#include "object_table.h"

#include <stddef.h>
#include <stdint.h>

#include "lumira/ipc.h"
#include "lumira/scheduler.h"

enum {
  OBJECT_TABLE_CAPACITY = 16,
};

static const unsigned k_read = 1U;
static const unsigned k_duplicate = 2U;
static const unsigned k_write = 4U;

typedef enum ObjectKind {
  OBJECT_IDENTITY,
  OBJECT_EVENT,
  OBJECT_ENDPOINT,
  OBJECT_TRANSFER,
} ObjectKind;

typedef union ObjectValue {
  uint64_t identity;
  KernelEvent* event;
  IpcEndpoint* endpoint;
  EndpointInbox* transfer;
} ObjectValue;

typedef struct Object {
  ObjectKind kind;
  ObjectValue value;
  size_t references;
} Object;

typedef struct ObjectEntry {
  Object* object;
  ObjectHandle token;
  unsigned rights;
} ObjectEntry;

struct ObjectTable {
  Object self;
  Object objects[OBJECT_TABLE_CAPACITY];
  ObjectEntry entries[OBJECT_TABLE_CAPACITY];
  ObjectDisposal disposal;
};

// Serialized kernel-lifetime namespace. Zero is reserved, including on wrap.
static ObjectHandle s_next_handle = 1;

static ObjectEntry* find_handle(ObjectTable* table, ObjectHandle handle);
static ObjectStatus
lookup(ObjectTable* table, ObjectHandle handle, ObjectKind kind, unsigned rights, Object** out);
static Object* next_free_object(ObjectTable* table, size_t* cursor);
static ObjectEntry* next_free_entry(ObjectTable* table, size_t* cursor);
static ObjectHandle publish_handle(ObjectEntry* entry, Object* object, unsigned rights);
static ObjectStatus
insert_handle(ObjectTable* table, Object* object, unsigned rights, ObjectHandle* out);
static ObjectStatus attach_object(ObjectTable* table,
                                  ObjectKind kind,
                                  ObjectValue value,
                                  unsigned rights,
                                  ObjectHandle* out);
static void drop_handle(ObjectTable* table, ObjectEntry* entry);

size_t object_table_size(void) {
  return sizeof(ObjectTable);
}

ObjectTable*
object_table_initialize(void* storage, size_t bytes, uint64_t identity, ObjectDisposal disposal) {
  if (storage == NULL || bytes < sizeof(ObjectTable) ||
      (uintptr_t)storage % _Alignof(ObjectTable) != 0 || identity == 0 || disposal.event == NULL) {
    return NULL;
  }
  ObjectTable* table = storage;
  *table = (ObjectTable){.self = {.kind = OBJECT_IDENTITY, .value.identity = identity},
                         .disposal = disposal};
  return table;
}

uint64_t object_table_identity(const ObjectTable* table) {
  return table->self.value.identity;
}

ObjectStatus object_table_open_self(ObjectTable* table, ObjectHandle* out) {
  if (table == NULL || out == NULL) {
    return OBJECT_INVALID_ARGUMENT;
  }
  return insert_handle(table, &table->self, k_read | k_duplicate, out);
}

ObjectStatus object_table_query(ObjectTable* table, ObjectHandle handle, uint64_t* out_identity) {
  if (table == NULL || out_identity == NULL) {
    return OBJECT_INVALID_ARGUMENT;
  }
  Object* object;
  ObjectStatus status = lookup(table, handle, OBJECT_IDENTITY, k_read, &object);
  if (status == OBJECT_OK) {
    *out_identity = object->value.identity;
  }
  return status;
}

ObjectStatus object_table_attach_event(ObjectTable* table, KernelEvent* event, ObjectHandle* out) {
  if (table == NULL || event == NULL || out == NULL) {
    return OBJECT_INVALID_ARGUMENT;
  }
  return attach_object(table,
                       OBJECT_EVENT,
                       (ObjectValue){.event = event},
                       k_read | k_duplicate | k_write,
                       out);
}

ObjectStatus object_table_grant_event(ObjectTable* table,
                                      KernelEvent* event,
                                      ObjectEventAccess access,
                                      ObjectHandle* out) {
  if (table == NULL || event == NULL || out == NULL ||
      (access != OBJECT_EVENT_WAIT && access != OBJECT_EVENT_SIGNAL)) {
    return OBJECT_INVALID_ARGUMENT;
  }
  unsigned rights = access == OBJECT_EVENT_SIGNAL ? k_write : k_read;
  return attach_object(table, OBJECT_EVENT, (ObjectValue){.event = event}, rights, out);
}

static ObjectStatus attach_object(ObjectTable* table,
                                  ObjectKind kind,
                                  ObjectValue value,
                                  unsigned rights,
                                  ObjectHandle* out) {
  size_t cursor = 0;
  Object* object = next_free_object(table, &cursor);
  if (object == NULL) {
    return OBJECT_LIMIT;
  }
  ObjectStatus status = insert_handle(table, object, rights, out);
  if (status == OBJECT_OK) {
    object->kind = kind;
    object->value = value;
  }
  return status;
}

ObjectStatus object_table_lookup_event(ObjectTable* table,
                                       ObjectHandle handle,
                                       ObjectEventAccess access,
                                       KernelEvent** out) {
  if (table == NULL || out == NULL ||
      (access != OBJECT_EVENT_WAIT && access != OBJECT_EVENT_SIGNAL)) {
    return OBJECT_INVALID_ARGUMENT;
  }
  Object* object;
  unsigned needed = access == OBJECT_EVENT_SIGNAL ? k_write : k_read;
  ObjectStatus status = lookup(table, handle, OBJECT_EVENT, needed, &object);
  if (status == OBJECT_OK) {
    *out = object->value.event;
  }
  return status;
}

ObjectStatus object_table_attach_endpoint(ObjectTable* table,
                                          IpcEndpoint* endpoint,
                                          IpcDirection direction,
                                          ObjectHandle* out) {
  if (table == NULL || endpoint == NULL || out == NULL || table->disposal.endpoint == NULL ||
      (direction != IPC_SEND && direction != IPC_RECEIVE)) {
    return OBJECT_INVALID_ARGUMENT;
  }
  unsigned rights = direction == IPC_SEND ? k_write : k_read;
  return attach_object(table, OBJECT_ENDPOINT, (ObjectValue){.endpoint = endpoint}, rights, out);
}

ObjectStatus object_table_attach_channel(ObjectTable* table,
                                         IpcEndpoint* sender,
                                         IpcEndpoint* receiver,
                                         ObjectChannelHandles* out) {
  if (table == NULL || out == NULL || sender == NULL || receiver == NULL || sender == receiver ||
      table->disposal.endpoint == NULL) {
    return OBJECT_INVALID_ARGUMENT;
  }
  if (s_next_handle == 0 || s_next_handle == UINT64_MAX) {
    return OBJECT_LIMIT;
  }
  size_t entry_cursor = 0;
  ObjectEntry* send_entry = next_free_entry(table, &entry_cursor);
  ObjectEntry* receive_entry = next_free_entry(table, &entry_cursor);
  size_t object_cursor = 0;
  Object* send_object = next_free_object(table, &object_cursor);
  Object* receive_object = next_free_object(table, &object_cursor);
  if (send_entry == NULL || receive_entry == NULL || send_object == NULL ||
      receive_object == NULL) {
    return OBJECT_LIMIT;
  }

  // Both slots are known to be available before either owner is adopted.
  *send_object = (Object){.kind = OBJECT_ENDPOINT, .value.endpoint = sender};
  *receive_object = (Object){.kind = OBJECT_ENDPOINT, .value.endpoint = receiver};
  ObjectHandle send_handle = publish_handle(send_entry, send_object, k_write);
  ObjectHandle receive_handle = publish_handle(receive_entry, receive_object, k_read);
  *out = (ObjectChannelHandles){send_handle, receive_handle};
  return OBJECT_OK;
}

ObjectStatus object_table_lookup_endpoint(ObjectTable* table,
                                          ObjectHandle handle,
                                          IpcDirection direction,
                                          IpcEndpoint** out) {
  if (table == NULL || out == NULL || (direction != IPC_SEND && direction != IPC_RECEIVE)) {
    return OBJECT_INVALID_ARGUMENT;
  }
  Object* object;
  unsigned needed = direction == IPC_SEND ? k_write : k_read;
  ObjectStatus status = lookup(table, handle, OBJECT_ENDPOINT, needed, &object);
  if (status == OBJECT_OK) {
    *out = object->value.endpoint;
  }
  return status;
}

ObjectStatus
object_table_take_endpoint(ObjectTable* table, ObjectHandle handle, IpcEndpoint** out) {
  if (table == NULL || out == NULL) {
    return OBJECT_INVALID_ARGUMENT;
  }
  ObjectEntry* entry = find_handle(table, handle);
  if (entry == NULL) {
    return OBJECT_INVALID_HANDLE;
  }
  Object* object = entry->object;
  if (object->kind != OBJECT_ENDPOINT) {
    return OBJECT_TYPE_MISMATCH;
  }
  if (object->references != 1) {
    return OBJECT_ACCESS_DENIED;
  }
  // The endpoint remains open under its new owner.
  *out = object->value.endpoint;
  *entry = (ObjectEntry){0};
  *object = (Object){0};
  return OBJECT_OK;
}

ObjectStatus
object_table_attach_transfer(ObjectTable* table, EndpointInbox* inbox, ObjectHandle* out) {
  if (table == NULL || inbox == NULL || out == NULL || table->disposal.transfer == NULL) {
    return OBJECT_INVALID_ARGUMENT;
  }
  return attach_object(table, OBJECT_TRANSFER, (ObjectValue){.transfer = inbox}, k_write, out);
}

ObjectStatus
object_table_lookup_transfer(ObjectTable* table, ObjectHandle handle, EndpointInbox** out) {
  if (table == NULL || out == NULL) {
    return OBJECT_INVALID_ARGUMENT;
  }
  Object* object;
  ObjectStatus status = lookup(table, handle, OBJECT_TRANSFER, k_write, &object);
  if (status == OBJECT_OK) {
    *out = object->value.transfer;
  }
  return status;
}

ObjectStatus
object_table_duplicate_read_only(ObjectTable* table, ObjectHandle source, ObjectHandle* out) {
  if (table == NULL || out == NULL) {
    return OBJECT_INVALID_ARGUMENT;
  }
  const ObjectEntry* entry = find_handle(table, source);
  if (entry == NULL) {
    return OBJECT_INVALID_HANDLE;
  }
  const unsigned needed = k_read | k_duplicate;
  if ((entry->rights & needed) != needed) {
    return OBJECT_ACCESS_DENIED;
  }
  return insert_handle(table, entry->object, k_read, out);
}

ObjectStatus object_table_close(ObjectTable* table, ObjectHandle handle) {
  if (table == NULL) {
    return OBJECT_INVALID_ARGUMENT;
  }
  ObjectEntry* entry = find_handle(table, handle);
  if (entry == NULL) {
    return OBJECT_INVALID_HANDLE;
  }
  drop_handle(table, entry);
  return OBJECT_OK;
}

size_t object_table_drain(ObjectTable* table) {
  size_t closed = 0;
  for (size_t i = 0; i < OBJECT_TABLE_CAPACITY; ++i) {
    if (table->entries[i].token != 0) {
      drop_handle(table, &table->entries[i]);
      ++closed;
    }
  }
  return closed;
}

bool object_table_empty(const ObjectTable* table) {
  for (size_t i = 0; i < OBJECT_TABLE_CAPACITY; ++i) {
    if (table->entries[i].token != 0 || table->objects[i].references != 0) {
      return false;
    }
  }
  return table->self.references == 0;
}

static ObjectEntry* find_handle(ObjectTable* table, ObjectHandle handle) {
  if (handle == 0) {
    return NULL;
  }
  for (size_t i = 0; i < OBJECT_TABLE_CAPACITY; ++i) {
    if (table->entries[i].token == handle) {
      return &table->entries[i];
    }
  }
  return NULL;
}

static ObjectStatus
lookup(ObjectTable* table, ObjectHandle handle, ObjectKind kind, unsigned rights, Object** out) {
  const ObjectEntry* entry = find_handle(table, handle);
  if (entry == NULL) {
    return OBJECT_INVALID_HANDLE;
  }
  if (entry->object->kind != kind) {
    return OBJECT_TYPE_MISMATCH;
  }
  if ((entry->rights & rights) != rights) {
    return OBJECT_ACCESS_DENIED;
  }
  *out = entry->object;
  return OBJECT_OK;
}

static ObjectStatus
insert_handle(ObjectTable* table, Object* object, unsigned rights, ObjectHandle* out) {
  size_t cursor = 0;
  ObjectEntry* entry = next_free_entry(table, &cursor);
  if (s_next_handle == 0 || entry == NULL) {
    return OBJECT_LIMIT;
  }
  *out = publish_handle(entry, object, rights);
  return OBJECT_OK;
}

static ObjectHandle publish_handle(ObjectEntry* entry, Object* object, unsigned rights) {
  *entry = (ObjectEntry){.object = object, .token = s_next_handle++, .rights = rights};
  ++object->references;
  return entry->token;
}

static Object* next_free_object(ObjectTable* table, size_t* cursor) {
  while (*cursor < OBJECT_TABLE_CAPACITY) {
    Object* object = &table->objects[(*cursor)++];
    if (object->references == 0) {
      return object;
    }
  }
  return NULL;
}

static ObjectEntry* next_free_entry(ObjectTable* table, size_t* cursor) {
  while (*cursor < OBJECT_TABLE_CAPACITY) {
    ObjectEntry* entry = &table->entries[(*cursor)++];
    if (entry->token == 0) {
      return entry;
    }
  }
  return NULL;
}

static void drop_handle(ObjectTable* table, ObjectEntry* entry) {
  Object* object = entry->object;
  *entry = (ObjectEntry){0};
  --object->references;
  if (object->references != 0 || object->kind == OBJECT_IDENTITY) {
    return;
  }
  ObjectKind kind = object->kind;
  ObjectValue value = object->value;
  *object = (Object){0};
  if (kind == OBJECT_EVENT) {
    table->disposal.event(table->disposal.event_context, value.event);
  } else if (kind == OBJECT_ENDPOINT) {
    table->disposal.endpoint(value.endpoint);
  } else {
    table->disposal.transfer(value.transfer);
  }
}
