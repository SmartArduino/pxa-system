#include "core/request_internal.h"
#include "core/runtime_internal.h"

#include <string.h>

uint32_t pxa_request_table_bucket_count(uint16_t per_owner_capacity) {
    uint32_t target = (uint32_t)per_owner_capacity * 2u;
    uint32_t result = 1;
    while (result < target && result <= UINT32_MAX / 2u) result *= 2u;
    return result;
}

static uint32_t request_hash(const pxa_request_table_t *table,
                             pxa_request_token_t request_token) {
    return ((uint32_t)(request_token ^ (request_token >> 32)) * UINT32_C(2654435761)) &
           (table->buckets_per_owner - 1u);
}

static uint16_t *owner_buckets(pxa_request_table_t *table,
                               uint32_t owner_index) {
    return table->buckets +
           (size_t)owner_index * table->buckets_per_owner;
}

static const uint16_t *owner_buckets_const(
    const pxa_request_table_t *table, uint32_t owner_index) {
    return table->buckets +
           (size_t)owner_index * table->buckets_per_owner;
}

static uint32_t find_request_index(const pxa_request_table_t *table,
                                   uint32_t owner_index,
                                   pxa_request_token_t request_token) {
    uint32_t index;
    if (table == NULL || table->slots == NULL || table->buckets == NULL ||
        table->buckets_per_owner == 0 || owner_index >= table->owner_capacity) {
        return PXA_REQUEST_INDEX_NONE;
    }
    index = owner_buckets_const(table, owner_index)
        [request_hash(table, request_token)];
    while (index != PXA_REQUEST_INDEX_NONE) {
        const pxa_request_slot_t *request = &table->slots[index];
        if (request->occupied && request->owner_index == owner_index &&
            request->request_token == request_token) {
            return index;
        }
        index = request->hash_next;
    }
    return PXA_REQUEST_INDEX_NONE;
}

static void encode_completion_header(uint8_t *header,
                                     const pxa_request_slot_t *request,
                                     pxa_status_t result, size_t payload_size) {
    pxa_wire_generated_store_u16(header, request->service);
    pxa_wire_generated_store_u16(header + 2, request->opcode);
    pxa_wire_generated_store_u64(header + PXA_WIRE_REQUEST_TOKEN_OFFSET, request->request_token);
    pxa_wire_generated_store_u32(header + PXA_WIRE_PAYLOAD_LEN_OFFSET, (uint32_t)(4u + payload_size));
    pxa_wire_generated_store_u32(header + PXA_WIRE_FLAGS_OFFSET, 0);
    pxa_wire_generated_store_u32(header + PXA_ENVELOPE_SIZE, (uint32_t)result);
}

/* Both public completion APIs validate the parts before entering here.
 * A cancelled request without a reservation allocates only during flush. */
static pxa_status_t prepare_completion(
    pxa_event_pool_t *pool, pxa_request_slot_t *request, pxa_status_t result,
    const pxa_bytes_t *parts, size_t part_count, size_t payload_size) {
    uint8_t header[PXA_ENVELOPE_SIZE + 4u];
    uint32_t index = request->completion_event;
    pxa_status_t status;
    size_t size;
    if (payload_size > PXA_MAX_CONTROL_MESSAGE - sizeof(header))
        return PXA_STATUS_INVALID_ARGUMENT;
    size = sizeof(header) + payload_size;
    if (index == PXA_REQUEST_INDEX_NONE) {
        status = pxa_event_pool_allocate(pool, request->owner_index, size, 1, 0, &index);
        if (status != PXA_STATUS_OK) return status;
    } else if (index >= pool->event_capacity || !pool->slots[index].occupied ||
               pool->slots[index].owner_index != request->owner_index ||
               size > pool->slots[index].size) {
        return PXA_STATUS_LIMIT_EXCEEDED;
    }
    uint8_t *destination = pool->slots[index].contiguous
        ? pool->block_data + (size_t)pool->slots[index].first_block * pool->block_size
        : header;
    encode_completion_header(destination, request, result, payload_size);
    if (destination == header || payload_size != 0) {
        status = pxa_event_pool_write(pool, index,
            (pxa_bytes_t){destination, sizeof(header)}, parts, part_count);
        if (status != PXA_STATUS_OK) {
            if (!request->completion_reserved) pxa_event_pool_release(pool, index);
            return status;
        }
    }
    if (request->completion_reserved && size < pool->slots[index].size)
        pxa_event_pool_trim(pool, index, (uint16_t)size);
    request->completion_event = (uint16_t)index;
    request->completion_reserved = 0;
    return PXA_STATUS_OK;
}

static void completion_enqueue(pxa_request_table_t *table,
                               pxa_request_owner_t *owner,
                               uint32_t request_index) {
    pxa_request_slot_t *request = &table->slots[request_index];
    if (request->completion_queued) return;
    request->completion_queued = 1;
    request->completion.next = PXA_REQUEST_INDEX_NONE;
    if (owner->completion_tail == PXA_REQUEST_INDEX_NONE) {
        owner->completion_head = request_index;
    } else {
        table->slots[owner->completion_tail].completion.next = request_index;
    }
    owner->completion_tail = request_index;
}

static void remove_request(pxa_request_table_t *table,
                           pxa_request_owner_t *owner, uint32_t owner_index,
                           uint32_t request_index, int keep_event,
                           pxa_event_pool_t *event_pool) {
    pxa_request_slot_t *request = &table->slots[request_index];
    uint16_t *bucket = &owner_buckets(table, owner_index)
        [request_hash(table, request->request_token)];
    uint16_t *hash_link = bucket;
    uint16_t *owner_link = &owner->request_head;
    while (*hash_link != PXA_REQUEST_INDEX_NONE &&
           *hash_link != request_index) {
        hash_link = &table->slots[*hash_link].hash_next;
    }
    if (*hash_link == request_index) *hash_link = request->hash_next;
    while (*owner_link != PXA_REQUEST_INDEX_NONE &&
           *owner_link != request_index) {
        owner_link = &table->slots[*owner_link].link.owner_next;
    }
    if (*owner_link == request_index) *owner_link = request->link.owner_next;
    if (!keep_event && request->completion_event != PXA_REQUEST_INDEX_NONE) {
        pxa_event_pool_release(event_pool, request->completion_event);
    }
    memset(request, 0, sizeof(*request));
    request->completion_event = PXA_REQUEST_INDEX_NONE;
    request->link.next_free = table->free_head;
    table->free_head = request_index;
    if (owner->count != 0) owner->count--;
    if (table->count != 0) table->count--;
}

void pxa_request_table_init(pxa_request_table_t *table,
                            pxa_request_slot_t *slots, uint16_t capacity,
                            uint16_t *buckets, uint32_t buckets_per_owner,
                            uint16_t owner_capacity) {
    size_t bucket_total = (size_t)buckets_per_owner * owner_capacity;
    uint32_t index;
    if (table == NULL) return;
    memset(table, 0, sizeof(*table));
    table->slots = slots;
    table->buckets = buckets;
    table->capacity = capacity;
    table->owner_capacity = owner_capacity;
    table->buckets_per_owner = buckets_per_owner;
    if (slots != NULL) {
        memset(slots, 0, (size_t)capacity * sizeof(*slots));
        for (index = 0; index < capacity; ++index) {
            slots[index].completion_event = PXA_REQUEST_INDEX_NONE;
            slots[index].link.next_free = index + 1u < capacity
                                         ? index + 1u
                                         : PXA_REQUEST_INDEX_NONE;
        }
    }
    if (buckets != NULL)
        memset(buckets, 0xff, bucket_total * sizeof(*buckets));
    table->free_head = capacity == 0 ? PXA_REQUEST_INDEX_NONE : 0;
}

void pxa_request_owner_init(pxa_request_owner_t *owner) {
    if (owner == NULL) return;
    owner->request_head = PXA_REQUEST_INDEX_NONE;
    owner->completion_head = PXA_REQUEST_INDEX_NONE;
    owner->completion_tail = PXA_REQUEST_INDEX_NONE;
    owner->count = 0;
}

uint16_t pxa_request_owner_count(const pxa_request_owner_t *owner) {
    return owner == NULL ? 0 : owner->count;
}

pxa_status_t pxa_request_table_begin(
    pxa_request_table_t *table, pxa_request_owner_t *owner,
    uint32_t owner_index, uint16_t per_owner_capacity, pxa_request_token_t request_token,
    uint16_t service, uint16_t opcode, pxa_authority_t authority) {
    uint32_t request_index;
    uint32_t hash;
    pxa_request_slot_t *request;
    if (table == NULL || owner == NULL || request_token == 0 || service == 0 ||
        opcode == 0 || owner_index >= table->owner_capacity) {
        return PXA_STATUS_INVALID_ARGUMENT;
    }
    if (find_request_index(table, owner_index, request_token) !=
        PXA_REQUEST_INDEX_NONE) {
        return PXA_STATUS_BUSY;
    }
    if (table->next_identity == UINT64_MAX ||
        owner->count >= per_owner_capacity ||
        table->free_head == PXA_REQUEST_INDEX_NONE) {
        return PXA_STATUS_RESOURCE_LIMIT;
    }
    request_index = table->free_head;
    request = &table->slots[request_index];
    table->free_head = request->link.next_free;
    /* Initialization and both release paths clear the flags. All other
     * live fields are overwritten below before publishing the request. */
    request->occupied = 1;
    request->identity = ++table->next_identity;
    request->owner_index = (uint16_t)owner_index;
    request->request_token = request_token;
    request->service = service;
    request->opcode = opcode;
    request->authority = authority;
    request->completion_event = PXA_REQUEST_INDEX_NONE;
    request->link.owner_next = owner->request_head;
    owner->request_head = request_index;
    hash = request_hash(table, request_token);
    request->hash_next = owner_buckets(table, owner_index)[hash];
    owner_buckets(table, owner_index)[hash] = request_index;
    owner->count++;
    ++table->count;
    if (table->count > table->peak) table->peak = table->count;
    return PXA_STATUS_OK;
}

pxa_status_t pxa_request_table_reserve_completion(
    pxa_request_table_t *table, pxa_request_owner_t *owner,
    uint32_t owner_index, pxa_event_pool_t *event_pool,
    pxa_request_token_t request_token, size_t payload_capacity) {
    const uint32_t index = find_request_index(table, owner_index, request_token);
    uint32_t event_index;
    pxa_status_t status;
    if (index == PXA_REQUEST_INDEX_NONE || owner == NULL || event_pool == NULL)
        return PXA_STATUS_NOT_FOUND;
    if (payload_capacity > PXA_MAX_CONTROL_MESSAGE - PXA_ENVELOPE_SIZE - 4u) {
        status = PXA_STATUS_LIMIT_EXCEEDED;
    } else {
        status = pxa_event_pool_allocate(
            event_pool, owner_index,
            PXA_ENVELOPE_SIZE + 4u + payload_capacity, 1, 0, &event_index);
    }
    if (status != PXA_STATUS_OK) {
        remove_request(table, owner, owner_index, index, 0, event_pool);
        return status;
    }
    table->slots[index].completion_event = event_index;
    table->slots[index].completion.capacity =
        (uint16_t)payload_capacity;
    table->slots[index].completion_reserved = 1;
    return PXA_STATUS_OK;
}

pxa_status_t pxa_request_table_commit(pxa_request_table_t *table,
                                      uint32_t owner_index,
                                      pxa_request_token_t request_token) {
    uint32_t request_index =
        find_request_index(table, owner_index, request_token);
    pxa_request_slot_t *request;
    if (request_index == PXA_REQUEST_INDEX_NONE) return PXA_STATUS_NOT_FOUND;
    request = &table->slots[request_index];
    if (request->cancelling || request->completion_queued ||
        (request->completion_event != PXA_REQUEST_INDEX_NONE &&
         !request->completion_reserved)) {
        return PXA_STATUS_CANCELLED;
    }
    request->committed = 1;
    return PXA_STATUS_OK;
}

static void append_completion(pxa_request_slot_t *request, uint32_t request_index,
                              pxa_event_pool_t *pool, pxa_event_mailbox_t *mailbox) {
    pool->slots[request->completion_event].link.completion_request = request_index;
    pxa_event_mailbox_append(pool, mailbox, request->completion_event);
    request->completion_in_mailbox = 1;
}

void pxa_request_table_flush(pxa_request_table_t *table,
                             pxa_request_owner_t *owner,
                             pxa_event_pool_t *event_pool,
                             pxa_event_mailbox_t *mailbox,
                             uint16_t mailbox_capacity) {
    while (owner->completion_head != PXA_REQUEST_INDEX_NONE &&
           mailbox->count < mailbox_capacity) {
        uint32_t request_index = owner->completion_head;
        pxa_request_slot_t *request = &table->slots[request_index];
        if (request->completion_event == PXA_REQUEST_INDEX_NONE &&
            prepare_completion(event_pool, request, PXA_STATUS_CANCELLED,
                               NULL, 0, 0) != PXA_STATUS_OK)
            return;
        owner->completion_head = request->completion.next;
        if (owner->completion_head == PXA_REQUEST_INDEX_NONE) {
            owner->completion_tail = PXA_REQUEST_INDEX_NONE;
        }
        append_completion(request, request_index, event_pool, mailbox);
    }
}

pxa_status_t pxa_request_table_cancel(
    pxa_request_table_t *table, pxa_request_owner_t *owner,
    uint32_t owner_index, pxa_event_pool_t *event_pool,
    pxa_event_mailbox_t *mailbox, uint16_t mailbox_capacity,
    pxa_request_token_t request_token) {
    uint32_t request_index =
        find_request_index(table, owner_index, request_token);
    pxa_request_slot_t *request;
    if (request_index == PXA_REQUEST_INDEX_NONE) return PXA_STATUS_OK;
    request = &table->slots[request_index];
    if (request->committed || request->completion_queued ||
        (request->completion_event != PXA_REQUEST_INDEX_NONE &&
         !request->completion_reserved)) {
        return PXA_STATUS_OK;
    }
    if (request->completion_reserved) {
        pxa_status_t status = prepare_completion(
            event_pool, request, PXA_STATUS_CANCELLED, NULL, 0, 0);
        if (status != PXA_STATUS_OK) return status;
    }
    request->cancelling = 1;
    completion_enqueue(table, owner, request_index);
    pxa_request_table_flush(table, owner, event_pool, mailbox,
                            mailbox_capacity);
    return PXA_STATUS_OK;
}

void pxa_request_table_revoke_authority(
    pxa_request_table_t *table, pxa_request_owner_t *owner,
    pxa_event_pool_t *event_pool,
    pxa_event_mailbox_t *mailbox, uint16_t mailbox_capacity,
    pxa_authority_t authority) {
    uint32_t index = owner->request_head;
    while (index != PXA_REQUEST_INDEX_NONE) {
        pxa_request_slot_t *request = &table->slots[index];
        if (request->authority == authority && !request->committed &&
            !request->completion_queued &&
            (request->completion_event == PXA_REQUEST_INDEX_NONE ||
             request->completion_reserved)) {
            if (request->completion_reserved &&
                prepare_completion(event_pool, request, PXA_STATUS_CANCELLED,
                                   NULL, 0, 0) != PXA_STATUS_OK) {
                index = request->link.owner_next;
                continue;
            }
            request->cancelling = 1;
            completion_enqueue(table, owner, index);
        }
        index = request->link.owner_next;
    }
    pxa_request_table_flush(table, owner, event_pool, mailbox,
                            mailbox_capacity);
}

void pxa_request_table_delivered(pxa_request_table_t *table,
    pxa_request_owner_t *owner, uint32_t owner_index,
    uint32_t request_index, uint32_t event_index, pxa_event_pool_t *event_pool) {
    if (request_index >= table->capacity) return;
    pxa_request_slot_t *request = &table->slots[request_index];
    if (!request->occupied || request->owner_index != owner_index ||
        !request->completion_in_mailbox || request->completion_event != event_index)
        return;
    remove_request(table, owner, owner_index, request_index, 1, event_pool);
}

void pxa_request_table_clear_owner(pxa_request_table_t *table,
                                   pxa_request_owner_t *owner,
                                   uint32_t owner_index,
                                   pxa_event_pool_t *event_pool) {
    uint32_t index = owner->request_head;
    while (index != PXA_REQUEST_INDEX_NONE) {
        uint32_t next = table->slots[index].link.owner_next;
        if (table->slots[index].completion_event != PXA_REQUEST_INDEX_NONE &&
            !table->slots[index].completion_in_mailbox) {
            pxa_event_pool_release(event_pool,
                                   table->slots[index].completion_event);
        }
        memset(&table->slots[index], 0, sizeof(table->slots[index]));
        table->slots[index].completion_event = PXA_REQUEST_INDEX_NONE;
        table->slots[index].link.next_free = table->free_head;
        table->free_head = index;
        if (table->count != 0) --table->count;
        index = next;
    }
    if (owner->count != 0)
        memset(owner_buckets(table, owner_index), 0xff,
               (size_t)table->buckets_per_owner * sizeof(*table->buckets));
    pxa_request_owner_init(owner);
}

pxa_status_t pxa_request_begin(pxa_runtime_t *runtime,
                               pxa_component_t component_ref,
                               pxa_request_token_t request_token, uint16_t service,
                               uint16_t opcode, pxa_authority_t authority) {
    uint32_t component_index;
    pxa_component_slot_t *component = pxa_runtime_find_component(
        runtime, component_ref, &component_index);
    if (request_token == 0 || service == 0 || opcode == 0) {
        return PXA_STATUS_INVALID_ARGUMENT;
    }
    if (component == NULL) return PXA_STATUS_NOT_FOUND;
    if (component->state != PXA_COMPONENT_STARTING &&
        component->state != PXA_COMPONENT_RUNNING) {
        return PXA_STATUS_BAD_STATE;
    }
    if (authority != 0 && pxa_runtime_authority_is_revoked(
                              runtime, component_index, authority)) {
        return PXA_STATUS_DENIED;
    }
    return pxa_request_table_begin(
        &runtime->requests, &component->requests, component_index,
        runtime->limits.max_requests_per_component, request_token, service,
        opcode, authority);
}

pxa_status_t pxa_request_begin_reserved(
    pxa_runtime_t *runtime, pxa_component_t component_ref,
    pxa_request_token_t request_token, uint16_t service, uint16_t opcode,
    pxa_authority_t authority, size_t payload_capacity) {
    uint32_t component_index;
    pxa_component_slot_t *component;
    pxa_status_t status = pxa_request_begin(
        runtime, component_ref, request_token, service, opcode, authority);
    if (status != PXA_STATUS_OK) return status;
    component = pxa_runtime_find_component(runtime, component_ref,
                                            &component_index);
    if (component == NULL) return PXA_STATUS_NOT_FOUND;
    return pxa_request_table_reserve_completion(
        &runtime->requests, &component->requests, component_index,
        &runtime->event_pool, request_token, payload_capacity);
}

pxa_status_t pxa_request_commit(pxa_runtime_t *runtime,
                                pxa_component_t component_ref,
                                pxa_request_token_t request_token) {
    uint32_t component_index;
    pxa_component_slot_t *component = pxa_runtime_find_component(
        runtime, component_ref, &component_index);
    if (component == NULL) return PXA_STATUS_NOT_FOUND;
    return pxa_request_table_commit(&runtime->requests, component_index,
                                    request_token);
}

static pxa_status_t complete_request(
    pxa_runtime_t *runtime, pxa_component_t component_ref,
    pxa_request_token_t token, pxa_status_t result,
    const pxa_bytes_t *parts, size_t part_count, size_t payload_size) {
    uint32_t owner_index;
    uint32_t index;
    pxa_request_slot_t *request;
    pxa_status_t status;
    pxa_component_slot_t *component =
        pxa_runtime_find_component(runtime, component_ref, &owner_index);
    if (component == NULL) return PXA_STATUS_NOT_FOUND;
    if (component->state != PXA_COMPONENT_STARTING &&
        component->state != PXA_COMPONENT_RUNNING &&
        component->state != PXA_COMPONENT_STOP_REQUESTED)
        return PXA_STATUS_BAD_STATE;
    index = find_request_index(&runtime->requests, owner_index, token);
    if (index == PXA_REQUEST_INDEX_NONE) return PXA_STATUS_NOT_FOUND;
    request = &runtime->requests.slots[index];
    if (request->completion_queued ||
        (request->completion_event != PXA_REQUEST_INDEX_NONE &&
         !request->completion_reserved))
        return PXA_STATUS_NOT_FOUND;
    if (request->completion_reserved && payload_size > request->completion.capacity) {
        /* Accepted requests must receive exactly one final result even if
         * a backend exceeds its declared result bound. */
        result = PXA_STATUS_LIMIT_EXCEEDED;
        part_count = payload_size = 0;
    }
    status = prepare_completion(&runtime->event_pool, request, result,
                                parts, part_count, payload_size);
    if (status != PXA_STATUS_OK) return status;
    /* Never bypass an earlier completion waiting for space or an event. */
    if (component->requests.completion_head == PXA_REQUEST_INDEX_NONE &&
        component->mailbox.count < runtime->limits.mailbox_capacity) {
        request->completion_queued = 1;
        append_completion(request, index, &runtime->event_pool, &component->mailbox);
    } else {
        completion_enqueue(&runtime->requests, &component->requests, index);
        pxa_request_table_flush(&runtime->requests, &component->requests,
                                &runtime->event_pool, &component->mailbox,
                                runtime->limits.mailbox_capacity);
    }
    return PXA_STATUS_OK;
}

pxa_status_t pxa_request_complete(pxa_runtime_t *runtime,
                                  pxa_component_t component_ref,
                                  pxa_request_token_t request_token, pxa_status_t result,
                                  const void *payload, size_t payload_size) {
    const pxa_bytes_t part = {payload, payload_size};
    if (request_token == 0 || !pxa_status_is_known(result) ||
        (payload == NULL && payload_size != 0) ||
        (result != PXA_STATUS_OK && payload_size != 0))
        return PXA_STATUS_INVALID_ARGUMENT;
    return complete_request(runtime, component_ref, request_token, result,
                            &part, payload_size != 0, payload_size);
}

pxa_status_t pxa_request_completev(pxa_runtime_t *runtime,
    pxa_component_t component_ref, pxa_request_token_t request_token,
    pxa_status_t result, const pxa_bytes_t *parts, size_t part_count) {
    size_t bytes = 0;
    if (!request_token || !pxa_status_is_known(result) || (!parts && part_count))
        return PXA_STATUS_INVALID_ARGUMENT;
    for (size_t i = 0; i < part_count; ++i) {
        if ((!parts[i].data && parts[i].size) ||
            parts[i].size > PXA_MAX_CONTROL_MESSAGE - PXA_ENVELOPE_SIZE - 4u - bytes)
            return PXA_STATUS_INVALID_ARGUMENT;
        bytes += parts[i].size;
    }
    if (result != PXA_STATUS_OK && bytes != 0) return PXA_STATUS_INVALID_ARGUMENT;
    return complete_request(runtime, component_ref, request_token, result,
                            parts, part_count, bytes);
}

pxa_status_t pxa_request_cancel(pxa_runtime_t *runtime,
                                pxa_component_t component_ref,
                                pxa_request_token_t request_token) {
    uint32_t component_index;
    pxa_component_slot_t *component;
    if (request_token == 0) return PXA_STATUS_INVALID_ARGUMENT;
    component = pxa_runtime_find_component(runtime, component_ref,
                                           &component_index);
    if (component == NULL) return PXA_STATUS_NOT_FOUND;
    if (component->state != PXA_COMPONENT_STARTING &&
        component->state != PXA_COMPONENT_RUNNING &&
        component->state != PXA_COMPONENT_STOP_REQUESTED) {
        return PXA_STATUS_BAD_STATE;
    }
    return pxa_request_table_cancel(
        &runtime->requests, &component->requests, component_index,
        &runtime->event_pool, &component->mailbox,
        runtime->limits.mailbox_capacity, request_token);
}

static const pxa_request_slot_t *find_active_request(
    const pxa_runtime_t *runtime, pxa_component_t component_ref,
    pxa_request_token_t request_token) {
    uint32_t component_index, index;
    if (!pxa_runtime_is_valid(runtime) || request_token == 0 ||
        pxa_runtime_find_component_const(runtime, component_ref,
                                         &component_index) == NULL) return NULL;
    index = find_request_index(&runtime->requests, component_index, request_token);
    if (index == PXA_REQUEST_INDEX_NONE) return NULL;
    const pxa_request_slot_t *request = &runtime->requests.slots[index];
    if (request->cancelling || request->completion_queued ||
        (request->completion_event != PXA_REQUEST_INDEX_NONE && !request->completion_reserved))
        return NULL;
    return request;
}

uint8_t *pxa_request_borrow_completion(pxa_runtime_t *runtime,
                                       pxa_component_t component,
                                       pxa_request_token_t token, size_t capacity) {
    const pxa_request_slot_t *request = find_active_request(runtime, component, token);
    if (request == NULL || !request->committed || !request->completion_reserved ||
        capacity > request->completion.capacity)
        return NULL;
    pxa_event_pool_t *pool = &runtime->event_pool;
    const pxa_event_slot_t *event = &pool->slots[request->completion_event];
    if (!event->contiguous) return NULL;
    return pool->block_data + (size_t)event->first_block * pool->block_size +
           PXA_ENVELOPE_SIZE + 4u;
}

int pxa_request_is_active(const pxa_runtime_t *runtime,
                          pxa_component_t component_ref,
                          pxa_request_token_t request_token) {
    return find_active_request(runtime, component_ref, request_token) != NULL;
}

uint64_t pxa_request_identity(const pxa_runtime_t *runtime,
                              pxa_component_t component_ref,
                              pxa_request_token_t request_token) {
    const pxa_request_slot_t *request = find_active_request(runtime, component_ref, request_token);
    return request ? request->identity : 0;
}
