#include "ui/ui_internal.h"
#include "common/checked_math.h"

#include <limits.h>
#include <stddef.h>
#include <string.h>

#define PXA_UI_CHANGE_CHUNK_COUNT 8u
#define PXA_UI_LINEAR_CHANGES 4u

typedef struct pxa_ui_change_chunk pxa_ui_change_chunk_t;

struct pxa_ui_change_chunk {
    pxa_ui_change_chunk_t *next;
    pxa_ui_change_t changes[];
};

/* Owned by a single commit, including nested commits on other entries. */
struct pxa_ui_edits {
    pxa_ui_change_chunk_t *chunks;
    size_t slots_left;
    pxa_ui_change_t *head;
    pxa_ui_change_t *tail;
    pxa_ui_change_t **buckets;
    size_t bucket_count;
    size_t count;
    pxa_ui_change_t first;
};

typedef struct {
    uint32_t id;
    uint32_t parent;
    uint64_t event_mask;
    pxa_ui_node_type_t type;
    pxa_ui_control_type_t subtype;
    void *backend_handle;
} virtual_node_t;

static size_t change_hash(uint32_t node, size_t bucket_count) {
    uint32_t value = node;
    value ^= value >> 16;
    value *= UINT32_C(0x7feb352d);
    value ^= value >> 15;
    return (size_t)value & (bucket_count - 1u);
}

static pxa_status_t change_rehash(pxa_ui_service_t *service,
                                  pxa_ui_transaction_t *transaction,
                                  size_t bucket_count) {
    struct pxa_ui_edits *edits = transaction->edits;
    pxa_ui_change_t **buckets;
    pxa_ui_change_t *change;
    size_t bytes;
    if (bucket_count < PXA_UI_INITIAL_BUCKETS ||
        (bucket_count & (bucket_count - 1u)) != 0 ||
        bucket_count > SIZE_MAX / sizeof(*buckets))
        return PXA_STATUS_RESOURCE_LIMIT;
    bytes = bucket_count * sizeof(*buckets);
    buckets = (pxa_ui_change_t **)pxa_ui_alloc(service, bytes);
    if (buckets == NULL) return PXA_STATUS_RESOURCE_LIMIT;
    memset(buckets, 0, bytes);
    for (change = edits->head; change != NULL; change = change->next) {
        size_t bucket = change_hash(change->node, bucket_count);
        change->hash_next = buckets[bucket];
        buckets[bucket] = change;
    }
    pxa_ui_free(service, edits->buckets);
    edits->buckets = buckets;
    edits->bucket_count = bucket_count;
    return PXA_STATUS_OK;
}

static pxa_ui_change_t *find_change(pxa_ui_transaction_t *transaction,
                                       uint32_t node) {
    struct pxa_ui_edits *edits = transaction->edits;
    pxa_ui_change_t *change;
    size_t bucket;
    if (node == 0) return NULL;
    /* A short patch needs no separate hash table or bucket initialization. */
    if (edits->buckets == NULL) {
        for (change = edits->head; change != NULL; change = change->next)
            if (change->node == node) return change;
        return NULL;
    }
    bucket = change_hash(node, edits->bucket_count);
    for (change = edits->buckets[bucket]; change != NULL;
         change = change->hash_next)
        if (change->node == node) return change;
    return NULL;
}

static int virtual_find(const pxa_ui_entry_t *entry,
                        pxa_ui_transaction_t *transaction, uint32_t node,
                        virtual_node_t *output) {
    pxa_ui_change_t *change = find_change(transaction, node);
    const pxa_ui_node_t *active = NULL;
    if (node == 0 || output == NULL) return 0;
    if (change != NULL && (change->flags & PXA_UI_CHANGE_REMOVED) != 0)
        return 0;
    if (change != NULL && (change->flags & PXA_UI_CHANGE_CREATED) != 0) {
        output->id = change->node;
        output->parent = change->parent;
        output->event_mask = change->event_mask;
        output->type = change->type;
        output->subtype = change->subtype;
        output->backend_handle = change->backend_handle;
        return 1;
    }
    if (transaction->kind != PXA_UI_PATCH) return 0;
    active = pxa_ui_registry_find_const(entry, transaction->surface, node);
    if (active == NULL) return 0;
    output->id = active->id;
    output->parent = change != NULL &&
                             (change->flags & PXA_UI_CHANGE_MOVED) != 0
                         ? change->parent : active->parent;
    output->event_mask =
        change != NULL && (change->flags & PXA_UI_CHANGE_EVENT_MASK) != 0
            ? change->event_mask : active->event_mask;
    output->type = active->type;
    output->subtype = active->subtype;
    output->backend_handle = active->backend_handle;
    return 1;
}

static pxa_ui_change_t *allocate_change(pxa_ui_service_t *service,
                                       pxa_ui_transaction_t *transaction) {
    struct pxa_ui_edits *edits = transaction->edits;
    pxa_ui_change_chunk_t *chunk = edits->chunks;
    if (edits->count == 0) return &edits->first;
    /* Commit freezes the stream. Use the aligned, unused tail before
     * allocating chunks. Only separately allocated chunks enter the free list. */
    if (chunk == NULL && transaction->bytes != NULL) {
        size_t slot = edits->count - 1u;
        uintptr_t start = pxa_internal_align_pointer(
            (uintptr_t)(transaction->bytes + transaction->size),
            PXA_INTERNAL_WORKSPACE_ALIGNMENT);
        size_t offset = start - (uintptr_t)transaction->bytes;
        if (offset < transaction->capacity &&
            slot < (transaction->capacity - offset) / sizeof(pxa_ui_change_t))
            return (pxa_ui_change_t *)(void *)(transaction->bytes + offset) +
                   slot;
    }
    if (edits->slots_left == 0) {
        /* Grow to bounded chunks. Fall back to one slot under pressure. */
        size_t count = edits->count < PXA_UI_CHANGE_CHUNK_COUNT
                           ? edits->count + 1u
                           : PXA_UI_CHANGE_CHUNK_COUNT;
        chunk = (pxa_ui_change_chunk_t *)pxa_ui_alloc(
            service, sizeof(*chunk) + count * sizeof(chunk->changes[0]));
        if (chunk == NULL && count > 1u) {
            count = 1u;
            chunk = (pxa_ui_change_chunk_t *)pxa_ui_alloc(
                service, sizeof(*chunk) + sizeof(chunk->changes[0]));
        }
        if (chunk == NULL) return NULL;
        chunk->next = edits->chunks;
        edits->chunks = chunk;
        edits->slots_left = count;
    }
    return &chunk->changes[--edits->slots_left];
}

static pxa_ui_change_t *get_change(pxa_ui_service_t *service,
                                      pxa_ui_entry_t *entry,
                                      uint32_t node) {
    pxa_ui_transaction_t *transaction = &entry->transaction;
    struct pxa_ui_edits *edits = transaction->edits;
    pxa_ui_change_t *change = find_change(transaction, node);
    const pxa_ui_node_t *active;
    size_t bucket;
    pxa_status_t status;
    if (change != NULL) return change;
    if (edits->count == PXA_UI_LINEAR_CHANGES && edits->bucket_count == 0) {
        status = change_rehash(service, transaction, PXA_UI_INITIAL_BUCKETS);
        if (status != PXA_STATUS_OK) return NULL;
    } else if (edits->bucket_count != 0 &&
               edits->count >= edits->bucket_count - edits->bucket_count / 4u) {
        if (edits->bucket_count > SIZE_MAX / 2u) return NULL;
        status = change_rehash(service, transaction, edits->bucket_count * 2u);
        if (status != PXA_STATUS_OK) return NULL;
    }
    change = allocate_change(service, transaction);
    if (change == NULL) return NULL;
    memset(change, 0, sizeof(*change));
    change->node = node;
    active = pxa_ui_registry_find_const(entry, transaction->surface, node);
    if (active != NULL) {
        change->parent = active->parent;
        change->event_mask = active->event_mask;
        change->backend_handle = active->backend_handle;
        change->type = active->type;
        change->subtype = active->subtype;
    }
    if (edits->tail == NULL)
        edits->head = change;
    else
        edits->tail->next = change;
    edits->tail = change;
    if (edits->buckets != NULL) {
        bucket = change_hash(node, edits->bucket_count);
        change->hash_next = edits->buckets[bucket];
        edits->buckets[bucket] = change;
    }
    ++edits->count;
    return change;
}

void pxa_ui_transaction_reset(pxa_ui_service_t *service,
                              pxa_ui_transaction_t *transaction) {
    uint8_t *bytes;
    if (service == NULL || transaction == NULL) return;
    bytes = transaction->bytes;
    /* End the transaction before invoking a custom release callback.
     * Only the prefix written by the next transaction will be read. */
    memset(transaction, 0, offsetof(pxa_ui_transaction_t, inline_bytes));
    if (bytes != NULL) pxa_ui_free(service, bytes);
}

static int creates_cycle(const pxa_ui_entry_t *entry,
                         pxa_ui_transaction_t *transaction,
                         uint32_t node, uint32_t parent) {
    size_t remaining = entry->node_count + transaction->edits->count + 1u;
    while (parent != 0 && remaining-- != 0) {
        virtual_node_t value;
        if (parent == node) return 1;
        if (!virtual_find(entry, transaction, parent, &value)) return 0;
        parent = value.parent;
    }
    return parent != 0;
}

static int is_descendant(const pxa_ui_entry_t *entry,
                         pxa_ui_transaction_t *transaction,
                         uint32_t node, uint32_t ancestor) {
    size_t remaining = entry->node_count + transaction->edits->count + 1u;
    while (node != 0 && remaining-- != 0) {
        virtual_node_t value;
        if (node == ancestor) return 1;
        if (!virtual_find(entry, transaction, node, &value)) return 0;
        node = value.parent;
    }
    return 0;
}

static pxa_status_t mark_removed(pxa_ui_service_t *service,
                                 pxa_ui_entry_t *entry, uint32_t node) {
    pxa_ui_transaction_t *transaction = &entry->transaction;
    pxa_ui_node_chunk_t *chunk;
    pxa_ui_change_t *change;
    uint32_t index;
    change = get_change(service, entry, node);
    if (change == NULL) return PXA_STATUS_RESOURCE_LIMIT;
    change->flags |= PXA_UI_CHANGE_REMOVED;
    for (chunk = entry->chunks; chunk != NULL; chunk = chunk->next) {
        for (index = 0; index < PXA_UI_NODE_CHUNK_COUNT; ++index) {
            pxa_ui_node_t *candidate = &chunk->nodes[index];
            if (candidate->occupied && candidate->surface == transaction->surface &&
                candidate->id != node &&
                is_descendant(entry, transaction, candidate->id, node)) {
                change = get_change(service, entry, candidate->id);
                if (change == NULL) return PXA_STATUS_RESOURCE_LIMIT;
                change->flags |= PXA_UI_CHANGE_REMOVED;
            }
        }
    }
    for (change = transaction->edits->head; change != NULL;
         change = change->next) {
        if (change->node != node &&
            (change->flags & PXA_UI_CHANGE_CREATED) != 0 &&
            is_descendant(entry, transaction, change->node, node))
            change->flags |= PXA_UI_CHANGE_REMOVED;
    }
    return PXA_STATUS_OK;
}

static pxa_status_t validate_before(const pxa_ui_entry_t *entry,
                                    pxa_ui_transaction_t *transaction,
                                    uint32_t parent, uint32_t before) {
    virtual_node_t sibling;
    if (before == 0) return PXA_STATUS_OK;
    if (!virtual_find(entry, transaction, before, &sibling)) {
        const pxa_ui_node_t *active = pxa_ui_registry_find_const(
            entry, transaction->surface, before);
        if (transaction->kind != PXA_UI_REPLACE_SUBTREE || active == NULL)
            return PXA_STATUS_NOT_FOUND;
        sibling.id = active->id;
        sibling.parent = active->parent;
    }
    return sibling.parent == parent ? PXA_STATUS_OK
                                    : PXA_STATUS_INVALID_ARGUMENT;
}

static pxa_status_t validate_create(pxa_ui_service_t *service,
                                    pxa_ui_entry_t *entry,
                                    const uint8_t *payload, size_t size) {
    pxa_ui_transaction_t *transaction = &entry->transaction;
    virtual_node_t existing;
    virtual_node_t parent_value;
    uint32_t node;
    uint32_t parent;
    uint32_t before;
    uint8_t type;
    uint8_t subtype;
    pxa_ui_change_t *change;
    pxa_status_t status;
    if (size != 16 || payload[14] != 0 || payload[15] != 0)
        return PXA_STATUS_INVALID_ARGUMENT;
    node = pxa_read_u32(payload);
    parent = pxa_read_u32(payload + 4);
    before = pxa_read_u32(payload + 8);
    type = payload[12];
    subtype = payload[13];
    if (node == 0 || !pxa_ui_node_type_valid(type, subtype,
                                                service->config.features) ||
        virtual_find(entry, transaction, node, &existing) ||
        (transaction->kind == PXA_UI_PATCH &&
         pxa_ui_registry_find_const(entry, transaction->surface, node) !=
             NULL))
        return PXA_STATUS_INVALID_ARGUMENT;
    if (type == PXA_UI_NODE_ROOT) {
        if (parent != 0 || before != 0) return PXA_STATUS_INVALID_ARGUMENT;
    } else if (parent == 0) {
        return PXA_STATUS_NOT_FOUND;
    } else if (!virtual_find(entry, transaction, parent, &parent_value)) {
        const pxa_ui_node_t *active_parent =
            pxa_ui_registry_find_const(entry, transaction->surface, parent);
        if (transaction->kind != PXA_UI_REPLACE_SUBTREE ||
            node != transaction->node || active_parent == NULL)
            return PXA_STATUS_NOT_FOUND;
    }
    status = validate_before(entry, transaction, parent, before);
    if (status != PXA_STATUS_OK) return status;
    change = get_change(service, entry, node);
    if (change == NULL) return PXA_STATUS_RESOURCE_LIMIT;
    change->parent = parent;
    change->type = type;
    change->subtype = subtype;
    change->flags = PXA_UI_CHANGE_CREATED;
    return PXA_STATUS_OK;
}

static pxa_status_t validate_set(pxa_ui_service_t *service,
                                 pxa_ui_entry_t *entry,
                                 const uint8_t *payload, size_t size) {
    pxa_ui_transaction_t *transaction = &entry->transaction;
    virtual_node_t node;
    uint32_t id;
    uint16_t property;
    pxa_bytes_t value;
    pxa_status_t status;
    if (size < 6) return PXA_STATUS_INVALID_ARGUMENT;
    id = pxa_read_u32(payload);
    property = pxa_read_u16(payload + 4);
    if (!virtual_find(entry, transaction, id, &node))
        return PXA_STATUS_NOT_FOUND;
    value.data = payload + 6;
    value.size = size - 6u;
    status = pxa_ui_validate_property(service->config.features, property,
                                         node.type, node.subtype, value);
    if (status == PXA_STATUS_OK && property == PXA_UI_PROPERTY_EVENT_MASK) {
        pxa_ui_change_t *change = get_change(service, entry, id);
        if (change == NULL) return PXA_STATUS_RESOURCE_LIMIT;
        change->event_mask = pxa_read_u64(value.data);
        change->flags |= PXA_UI_CHANGE_EVENT_MASK;
    }
    return status;
}

static pxa_status_t validate_clear(pxa_ui_service_t *service,
                                   pxa_ui_entry_t *entry,
                                   const uint8_t *payload, size_t size) {
    pxa_ui_transaction_t *transaction = &entry->transaction;
    virtual_node_t node;
    uint32_t id;
    uint16_t property;
    pxa_status_t status;
    if (size != 6) return PXA_STATUS_INVALID_ARGUMENT;
    id = pxa_read_u32(payload);
    property = pxa_read_u16(payload + 4);
    if (!virtual_find(entry, transaction, id, &node))
        return PXA_STATUS_NOT_FOUND;
    status = pxa_ui_validate_clear_property(
        service->config.features, property, node.type, node.subtype);
    if (status == PXA_STATUS_OK && property == PXA_UI_PROPERTY_EVENT_MASK) {
        pxa_ui_change_t *change = get_change(service, entry, id);
        if (change == NULL) return PXA_STATUS_RESOURCE_LIMIT;
        change->event_mask = 0;
        change->flags |= PXA_UI_CHANGE_EVENT_MASK;
    }
    return status;
}

static pxa_status_t validate_move(pxa_ui_service_t *service,
                                  pxa_ui_entry_t *entry,
                                  const uint8_t *payload, size_t size) {
    pxa_ui_transaction_t *transaction = &entry->transaction;
    virtual_node_t node_value;
    virtual_node_t parent_value;
    uint32_t node;
    uint32_t parent;
    uint32_t before;
    pxa_ui_change_t *change;
    pxa_status_t status;
    if (transaction->kind != PXA_UI_PATCH || size != 12)
        return PXA_STATUS_INVALID_ARGUMENT;
    node = pxa_read_u32(payload);
    parent = pxa_read_u32(payload + 4);
    before = pxa_read_u32(payload + 8);
    if (!virtual_find(entry, transaction, node, &node_value) ||
        node_value.type == PXA_UI_NODE_ROOT ||
        !virtual_find(entry, transaction, parent, &parent_value) ||
        creates_cycle(entry, transaction, node, parent))
        return PXA_STATUS_INVALID_ARGUMENT;
    status = validate_before(entry, transaction, parent, before);
    if (status != PXA_STATUS_OK) return status;
    change = get_change(service, entry, node);
    if (change == NULL) return PXA_STATUS_RESOURCE_LIMIT;
    change->parent = parent;
    change->flags |= PXA_UI_CHANGE_MOVED;
    return PXA_STATUS_OK;
}

static pxa_status_t validate_remove(pxa_ui_service_t *service,
                                    pxa_ui_entry_t *entry,
                                    const uint8_t *payload, size_t size) {
    virtual_node_t node;
    uint32_t id;
    if (entry->transaction.kind != PXA_UI_PATCH || size != 4)
        return PXA_STATUS_INVALID_ARGUMENT;
    id = pxa_read_u32(payload);
    if (!virtual_find(entry, &entry->transaction, id, &node))
        return PXA_STATUS_NOT_FOUND;
    if (node.type == PXA_UI_NODE_ROOT)
        return PXA_STATUS_INVALID_ARGUMENT;
    return mark_removed(service, entry, id);
}

static pxa_status_t validate_command(pxa_ui_service_t *service,
                                     pxa_ui_entry_t *entry,
                                     uint8_t command, const uint8_t *payload,
                                     size_t size) {
    switch (command) {
        case PXA_UI_COMMAND_CREATE:
            return validate_create(service, entry, payload, size);
        case PXA_UI_COMMAND_SET_PROPERTY:
            return validate_set(service, entry, payload, size);
        case PXA_UI_COMMAND_CLEAR_PROPERTY:
            return validate_clear(service, entry, payload, size);
        case PXA_UI_COMMAND_MOVE:
            return validate_move(service, entry, payload, size);
        case PXA_UI_COMMAND_REMOVE:
            return validate_remove(service, entry, payload, size);
        default:
            return PXA_STATUS_UNSUPPORTED;
    }
}

static pxa_status_t validate_replacement(const pxa_ui_entry_t *entry) {
    const pxa_ui_transaction_t *transaction = &entry->transaction;
    const pxa_ui_change_t *change;
    const pxa_ui_node_t *target = NULL;
    size_t roots = 0;
    uint32_t expected_parent = 0;
    if (transaction->kind == PXA_UI_REPLACE_SUBTREE) {
        target = pxa_ui_registry_find_const(entry, transaction->surface,
                                               transaction->node);
        if (target == NULL) return PXA_STATUS_NOT_FOUND;
        expected_parent = target->parent;
    }
    for (change = transaction->edits->head; change != NULL;
         change = change->next) {
        if ((change->flags & PXA_UI_CHANGE_CREATED) == 0 ||
            (change->flags & PXA_UI_CHANGE_REMOVED) != 0)
            continue;
        if (change->type == PXA_UI_NODE_ROOT ||
            change->node == transaction->node) {
            ++roots;
            if (transaction->kind == PXA_UI_REPLACE_SURFACE) {
                if (change->type != PXA_UI_NODE_ROOT || change->parent != 0)
                    return PXA_STATUS_INVALID_ARGUMENT;
            } else if (change->node != transaction->node ||
                       change->parent != expected_parent ||
                       change->type == PXA_UI_NODE_ROOT) {
                return PXA_STATUS_INVALID_ARGUMENT;
            }
        }
    }
    return roots == 1 ? PXA_STATUS_OK : PXA_STATUS_INVALID_ARGUMENT;
}

/* Validation uses the final virtual tree, which intentionally hides removed
 * nodes. Replay must still resolve handles created earlier in the command
 * stream, even when their subtree is removed before commit. */
static void *replay_handle(pxa_ui_entry_t *entry, uint32_t id) {
    if (!id) return NULL;
    pxa_ui_change_t *change = find_change(&entry->transaction, id);
    if (change && (change->flags & PXA_UI_CHANGE_CREATED))
        return change->backend_handle;
    const pxa_ui_node_t *active = pxa_ui_registry_find_const(
        entry, entry->transaction.surface, id);
    return active ? active->backend_handle : NULL;
}

static pxa_status_t backend_command(pxa_ui_entry_t *entry,
                                    uint8_t opcode, uint8_t flags,
                                    const uint8_t *payload, size_t size,
                                    void *context) {
    pxa_ui_command_view_t command;
    void *created = NULL;
    pxa_status_t status;
    memset(&command, 0, sizeof(command));
    command.command = opcode;
    command.flags = flags;
    command.node = pxa_read_u32(payload);
    if (opcode == PXA_UI_COMMAND_CREATE) {
        command.parent = pxa_read_u32(payload + 4);
        command.before = pxa_read_u32(payload + 8);
        command.type = payload[12];
        command.subtype = payload[13];
    } else if (opcode == PXA_UI_COMMAND_SET_PROPERTY) {
        command.property = pxa_read_u16(payload + 4);
        command.value.data = payload + 6;
        command.value.size = size - 6u;
    } else if (opcode == PXA_UI_COMMAND_CLEAR_PROPERTY) {
        command.property = pxa_read_u16(payload + 4);
    } else if (opcode == PXA_UI_COMMAND_MOVE) {
        command.parent = pxa_read_u32(payload + 4);
        command.before = pxa_read_u32(payload + 8);
    }
    if (opcode != PXA_UI_COMMAND_CREATE)
        command.node_handle = replay_handle(entry, command.node);
    command.parent_handle = replay_handle(entry, command.parent);
    command.before_handle = replay_handle(entry, command.before);
    status = entry->backend.apply(entry->backend.context, context, &command,
                                  &created);
    if (status == PXA_STATUS_OK && opcode == PXA_UI_COMMAND_CREATE) {
        pxa_ui_change_t *change = find_change(&entry->transaction,
                                                 command.node);
        if (change == NULL) return PXA_STATUS_INTERNAL;
        change->backend_handle = created;
    }
    return status;
}

typedef enum { VALIDATE_COMMANDS, REPLAY_COMMANDS } command_phase_t;

static pxa_status_t iterate_commands(pxa_ui_service_t *service,
                                     pxa_ui_entry_t *entry,
                                     command_phase_t phase, void *context) {
    const uint8_t *bytes = entry->transaction.bytes != NULL
                               ? entry->transaction.bytes
                               : entry->transaction.inline_bytes;
    size_t size = entry->transaction.size;
    size_t offset = 0;
    if (size == 0) return PXA_STATUS_INVALID_ARGUMENT;
    while (offset < size) {
        uint8_t command;
        uint8_t flags;
        uint16_t length;
        pxa_status_t status;
        if (size - offset < 4) return PXA_STATUS_INVALID_ARGUMENT;
        command = bytes[offset];
        flags = bytes[offset + 1u];
        length = pxa_read_u16(bytes + offset + 2u);
        offset += 4;
        if ((flags & ~PXA_UI_COMMAND_OPTIONAL) != 0 || length > size - offset)
            return PXA_STATUS_INVALID_ARGUMENT;
        if (command < PXA_UI_COMMAND_CREATE ||
            command > PXA_UI_COMMAND_REMOVE) {
            if ((flags & PXA_UI_COMMAND_OPTIONAL) == 0)
                return PXA_STATUS_UNSUPPORTED;
        } else {
            if (phase == VALIDATE_COMMANDS)
                status = validate_command(service, entry, command, bytes + offset, length);
            else
                status = backend_command(entry, command, flags, bytes + offset,
                                         length, context);
            if (status != PXA_STATUS_OK) return status;
        }
        offset += length;
    }
    return PXA_STATUS_OK;
}

static pxa_ui_node_t *surface_root(pxa_ui_entry_t *entry,
                                      uint32_t surface) {
    pxa_ui_node_chunk_t *chunk;
    uint32_t index;
    for (chunk = entry->chunks; chunk != NULL; chunk = chunk->next)
        for (index = 0; index < PXA_UI_NODE_CHUNK_COUNT; ++index) {
            pxa_ui_node_t *node = &chunk->nodes[index];
            if (node->occupied && node->surface == surface &&
                node->type == PXA_UI_NODE_ROOT && node->parent == 0)
                return node;
        }
    return NULL;
}

static pxa_status_t publish_registry(pxa_ui_service_t *service,
                                     pxa_ui_entry_t *entry) {
    pxa_ui_transaction_t *transaction = &entry->transaction;
    pxa_ui_change_t *change;
    pxa_status_t status;
    for (change = transaction->edits->head; change != NULL;
         change = change->next) {
        pxa_ui_node_t *active;
        if ((change->flags & PXA_UI_CHANGE_MOVED) == 0 ||
            (change->flags & (PXA_UI_CHANGE_CREATED | PXA_UI_CHANGE_REMOVED)) !=
                0)
            continue;
        active = pxa_ui_registry_find(entry, transaction->surface,
                                      change->node);
        if (active != NULL && active->parent != change->parent) {
            status = pxa_ui_registry_detach(entry, active);
            if (status != PXA_STATUS_OK) return PXA_STATUS_INTERNAL;
        }
    }
    if (transaction->kind == PXA_UI_REPLACE_SURFACE) {
        pxa_ui_node_t *root = surface_root(entry, transaction->surface);
        if (root != NULL)
            (void)pxa_ui_registry_remove_subtree(
                service, entry, transaction->surface, root->id);
    } else if (transaction->kind == PXA_UI_REPLACE_SUBTREE) {
        status = pxa_ui_registry_remove_subtree(
            service, entry, transaction->surface, transaction->node);
        if (status != PXA_STATUS_OK) return PXA_STATUS_INTERNAL;
    } else {
        for (change = transaction->edits->head; change != NULL;
             change = change->next) {
            if ((change->flags & PXA_UI_CHANGE_REMOVED) != 0 &&
                (change->flags & PXA_UI_CHANGE_CREATED) == 0 &&
                pxa_ui_registry_find(entry, transaction->surface,
                                        change->node) != NULL) {
                status = pxa_ui_registry_remove_subtree(
                    service, entry, transaction->surface, change->node);
                if (status != PXA_STATUS_OK) return PXA_STATUS_INTERNAL;
            }
        }
    }
    for (change = transaction->edits->head; change != NULL;
         change = change->next) {
        pxa_ui_node_t *active;
        if ((change->flags & PXA_UI_CHANGE_CREATED) != 0) {
            if ((change->flags & PXA_UI_CHANGE_REMOVED) != 0) continue;
            status = pxa_ui_registry_insert(service, entry, transaction->surface, change);
            if (status != PXA_STATUS_OK) return PXA_STATUS_INTERNAL;
            continue;
        }
        active = pxa_ui_registry_find(entry, transaction->surface,
                                         change->node);
        if (active == NULL || (change->flags & PXA_UI_CHANGE_REMOVED) != 0)
            continue;
        if ((change->flags & PXA_UI_CHANGE_MOVED) != 0) {
            status = pxa_ui_registry_move(entry, active, change->parent);
            if (status != PXA_STATUS_OK) return PXA_STATUS_INTERNAL;
        }
        if ((change->flags & PXA_UI_CHANGE_EVENT_MASK) != 0)
            active->event_mask = change->event_mask;
    }
    {
        pxa_ui_surface_t *surface =
            pxa_ui_find_surface(entry, transaction->surface);
        if (surface == NULL) return PXA_STATUS_INTERNAL;
        surface->generation = transaction->generation;
        surface->environment.surface = surface->id;
    }
    return PXA_STATUS_OK;
}

static pxa_status_t finish_commit(pxa_ui_service_t *service,
                                  pxa_ui_entry_t *entry,
                                  uint64_t started_us,
                                  pxa_status_t status) {
    ++entry->commit_count;
    if (service->config.now_us != NULL) {
        uint64_t finished_us = service->config.now_us(
            service->config.clock_context);
        entry->last_commit_us = finished_us >= started_us
                                    ? finished_us - started_us : 0;
        if (entry->last_commit_us > entry->max_commit_us)
            entry->max_commit_us = entry->last_commit_us;
    }
    return status;
}

static pxa_status_t commit_commands(
    pxa_ui_service_t *service, pxa_ui_entry_t *entry) {
    pxa_ui_transaction_t *transaction;
    pxa_ui_transaction_info_t info;
    pxa_ui_change_t *change;
    void *backend_transaction = NULL;
    size_t creates = 0;
    uint64_t started_us = 0;
    pxa_status_t status;
    if (service->config.now_us != NULL)
        started_us = service->config.now_us(service->config.clock_context);
    transaction = &entry->transaction;
    status = iterate_commands(service, entry, VALIDATE_COMMANDS, NULL);
    if (status == PXA_STATUS_OK && transaction->kind != PXA_UI_PATCH)
        status = validate_replacement(entry);
    if (status != PXA_STATUS_OK)
        return finish_commit(service, entry, started_us, status);
    for (change = transaction->edits->head; change != NULL;
         change = change->next)
        if ((change->flags & PXA_UI_CHANGE_CREATED) != 0 &&
            (change->flags & PXA_UI_CHANGE_REMOVED) == 0)
            ++creates;
    status = pxa_ui_registry_reserve(service, entry, creates);
    if (status != PXA_STATUS_OK)
        return finish_commit(service, entry, started_us, status);
    memset(&info, 0, sizeof(info));
    info.component = entry->component;
    info.surface = transaction->surface;
    info.transaction = transaction->id;
    info.generation = transaction->generation;
    info.target = transaction->node;
    info.kind = transaction->kind;
    info.flags = transaction->flags;
    if (transaction->kind == PXA_UI_REPLACE_SUBTREE) {
        const pxa_ui_node_t *target = pxa_ui_registry_find_const(
            entry, transaction->surface, transaction->node);
        info.target_handle = target == NULL ? NULL : target->backend_handle;
    } else if (transaction->kind == PXA_UI_REPLACE_SURFACE) {
        pxa_ui_node_t *root = surface_root(entry, transaction->surface);
        info.target_handle = root == NULL ? NULL : root->backend_handle;
    }
    status = entry->backend.begin(entry->backend.context, &info,
                                  &backend_transaction);
    if (status == PXA_STATUS_OK)
        status = iterate_commands(service, entry, REPLAY_COMMANDS,
                                  backend_transaction);
    if (status == PXA_STATUS_OK)
        status = entry->backend.commit(entry->backend.context,
                                       backend_transaction);
    if (status != PXA_STATUS_OK) {
        if (backend_transaction != NULL)
            entry->backend.cancel(entry->backend.context, backend_transaction);
        return finish_commit(service, entry, started_us, status);
    }
    status = publish_registry(service, entry);
    if (status == PXA_STATUS_OK) pxa_ui_canvas_prune(service, entry);
    return finish_commit(service, entry, started_us, status);
}

pxa_status_t pxa_ui_transaction_commit(
    pxa_ui_service_t *service, pxa_ui_entry_t *entry) {
    struct pxa_ui_edits edits;
    pxa_status_t status;
    if (service == NULL || entry == NULL || !entry->transaction.active ||
        entry->transaction.edits != NULL)
        return PXA_STATUS_BAD_STATE;
    /* get_change initializes the first slot on demand. Keep the reentrancy
     * guard set through backend callbacks and all scratch releases. */
    memset(&edits, 0, offsetof(struct pxa_ui_edits, first));
    entry->transaction.edits = &edits;
    status = commit_commands(service, entry);
    while (edits.chunks != NULL) {
        pxa_ui_change_chunk_t *chunk = edits.chunks;
        edits.chunks = chunk->next;
        pxa_ui_free(service, chunk);
    }
    if (edits.buckets != NULL) pxa_ui_free(service, edits.buckets);
    entry->transaction.edits = NULL;
    return status;
}
