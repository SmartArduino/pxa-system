#include "core/event_internal.h"
#include "core/runtime_internal.h"

#include "core/slot_token.h"

#include <string.h>

#define PXA_EVENT_INDEX_NONE UINT16_MAX

_Static_assert(PXA_MAX_CONTROL_MESSAGE <= UINT16_MAX,
               "event lengths and reserved payload sizes must fit in a slot");

static const pxa_event_slot_t *find_event(const pxa_event_pool_t *pool,
                                          pxa_event_token_t token,
                                          uint32_t *index_out) {
    uint32_t index;
    uint32_t generation;
    const pxa_event_slot_t *event;
    if (pool == NULL || pool->slots == NULL ||
        !pxa_internal_event_token_decode(token, pool->event_capacity, &index,
                                         &generation)) {
        return NULL;
    }
    event = &pool->slots[index];
    if (!event->occupied || event->generation != generation) return NULL;
    if (index_out != NULL) *index_out = index;
    return event;
}

static void release_blocks(pxa_event_pool_t *pool, uint32_t first) {
    /* Splice the chain back intact to preserve contiguous runs. */
    uint32_t last = first;
    uint32_t count = 1;
    while (pool->block_next[last] != PXA_EVENT_INDEX_NONE) {
        last = pool->block_next[last];
        ++count;
    }
    pool->block_next[last] = pool->block_free_head;
    pool->block_free_head = (uint16_t)first;
    pool->block_free_count += count;
}

/* A completion owns the whole reservation until its final size is known.
 * Return unused blocks before enqueueing, even if the mailbox is full. */
void pxa_event_pool_trim(pxa_event_pool_t *pool, uint32_t event_index, uint16_t size) {
    pxa_event_slot_t *event = &pool->slots[event_index];
    uint32_t last = event->first_block;
    size_t remaining = size;
    if (size >= event->size) return;
    event->size = size;
    while (remaining > pool->block_size) {
        last = pool->block_next[last];
        remaining -= pool->block_size;
    }
    if (pool->block_next[last] != PXA_EVENT_INDEX_NONE) {
        release_blocks(pool, pool->block_next[last]);
        pool->block_next[last] = PXA_EVENT_INDEX_NONE;
    }
}

/* Walk consecutive block numbers once and transfer the whole physical span
 * with one memcpy. Fragmented chains still stop at every discontinuity. */
static size_t block_span(const pxa_event_pool_t *pool, uint32_t *block,
                         size_t skip, size_t remaining) {
    size_t available = pool->block_size - skip;
    while (available < remaining &&
           pool->block_next[*block] != PXA_EVENT_INDEX_NONE &&
           pool->block_next[*block] == *block + 1u) {
        ++*block;
        available += pool->block_size;
    }
    return available;
}

static size_t event_copy(const pxa_event_pool_t *pool,
                         const pxa_event_slot_t *event, size_t offset,
                         void *output, size_t capacity) {
    uint32_t block = event->first_block;
    size_t skip = offset;
    size_t remaining = (size_t)event->size - offset;
    size_t copied = 0;
    if (remaining > capacity) remaining = capacity;
    if (remaining == 0) return 0;
    if (event->contiguous) {
        memcpy(output, pool->block_data + (size_t)block * pool->block_size + offset,
               remaining);
        return remaining;
    }
    while (skip >= pool->block_size) {
        block = pool->block_next[block];
        skip -= pool->block_size;
    }
    while (copied < remaining) {
        const uint8_t *start = pool->block_data + (size_t)block * pool->block_size + skip;
        size_t part = block_span(pool, &block, skip, remaining - copied);
        if (part > remaining - copied) part = remaining - copied;
        memcpy((uint8_t *)output + copied, start, part);
        copied += part;
        skip = 0;
        block = pool->block_next[block];
    }
    return copied;
}

void pxa_event_pool_init(pxa_event_pool_t *pool, pxa_event_slot_t *slots,
                         uint16_t event_capacity, uint16_t *block_next,
                         uint8_t *block_data, uint16_t block_size,
                         uint16_t block_count) {
    uint32_t index;
    if (pool == NULL) return;
    memset(pool, 0, sizeof(*pool));
    pool->slots = slots;
    pool->block_next = block_next;
    pool->block_data = block_data;
    pool->event_capacity = event_capacity;
    pool->block_size = block_size;
    pool->block_count = block_count;
    if (slots != NULL) {
        memset(slots, 0, (size_t)event_capacity * sizeof(*slots));
        for (index = 0; index < event_capacity; ++index) {
            slots[index].generation = 1;
            slots[index].link.next_free = index + 1u < event_capacity
                                         ? index + 1u
                                         : PXA_EVENT_INDEX_NONE;
        }
    }
    if (block_next != NULL) {
        for (index = 0; index < block_count; ++index) {
            block_next[index] = index + 1u < block_count
                                    ? index + 1u
                                    : PXA_EVENT_INDEX_NONE;
        }
    }
    pool->event_free_head = event_capacity == 0 ? PXA_EVENT_INDEX_NONE : 0;
    pool->block_free_head = block_count == 0 ? PXA_EVENT_INDEX_NONE : 0;
    pool->block_free_count = block_count;
}

void pxa_event_mailbox_init(pxa_event_mailbox_t *mailbox) {
    if (mailbox == NULL) return;
    mailbox->head = PXA_EVENT_INDEX_NONE;
    mailbox->tail = PXA_EVENT_INDEX_NONE;
    mailbox->count = 0;
}

uint16_t pxa_event_mailbox_count(const pxa_event_mailbox_t *mailbox) {
    return mailbox == NULL ? 0 : mailbox->count;
}

pxa_status_t pxa_event_pool_allocate(pxa_event_pool_t *pool,
                                     uint32_t owner_index, size_t size,
                                     uint8_t reliable, uint64_t coalesce_key,
                                     uint32_t *output) {
    size_t needed;
    uint32_t event_index;
    uint32_t first, last;
    uint8_t contiguous = 1;
    size_t count;
    if (pool == NULL || pool->slots == NULL || pool->block_next == NULL ||
        pool->block_data == NULL || pool->block_size == 0 || size == 0 ||
        size > PXA_MAX_CONTROL_MESSAGE || output == NULL) {
        return PXA_STATUS_INVALID_ARGUMENT;
    }
    needed = size <= pool->block_size ? 1u :
             (size + pool->block_size - 1u) / pool->block_size;
    if (pool->event_free_head == PXA_EVENT_INDEX_NONE ||
        needed > pool->block_free_count) {
        return PXA_STATUS_RESOURCE_LIMIT;
    }
    event_index = pool->event_free_head;
    pool->event_free_head = pool->slots[event_index].link.next_free;
    /* The free list already links exactly the blocks we want. */
    first = last = pool->block_free_head;
    for (count = 1; count < needed; ++count) {
        uint32_t next = pool->block_next[last];
        if (next != last + 1u) contiguous = 0;
        last = next;
    }
    pool->block_free_head = pool->block_next[last];
    pool->block_next[last] = PXA_EVENT_INDEX_NONE;
    pool->block_free_count -= needed;
    pool->slots[event_index].link.completion_request = PXA_EVENT_INDEX_NONE;
    pool->slots[event_index].occupied = 1;
    pool->slots[event_index].owner_index = (uint16_t)owner_index;
    pool->slots[event_index].size = (uint16_t)size;
    pool->slots[event_index].first_block = first;
    pool->slots[event_index].next_queue = PXA_EVENT_INDEX_NONE;
    pool->slots[event_index].reliable = reliable != 0;
    pool->slots[event_index].contiguous = contiguous;
    pool->slots[event_index].coalesce_key = coalesce_key;
    ++pool->event_count;
    if (pool->event_count > pool->event_peak)
        pool->event_peak = pool->event_count;
    if (pool->block_count - pool->block_free_count > pool->block_peak)
        pool->block_peak =
            (uint16_t)(pool->block_count - pool->block_free_count);
    *output = event_index;
    return PXA_STATUS_OK;
}

void pxa_event_pool_release(pxa_event_pool_t *pool, uint32_t event_index) {
    pxa_event_slot_t *event;
    if (pool == NULL || pool->slots == NULL ||
        event_index >= pool->event_capacity) {
        return;
    }
    event = &pool->slots[event_index];
    if (!event->occupied) return;
    release_blocks(pool, event->first_block);
    event->occupied = 0;
    /* Allocation overwrites all live fields before publishing this slot. */
    if (pool->event_count != 0) --pool->event_count;
    if (event->generation == UINT32_MAX) {
        event->link.next_free = PXA_EVENT_INDEX_NONE;
    } else {
        event->generation++;
        event->link.next_free = pool->event_free_head;
        pool->event_free_head = event_index;
    }
}

pxa_status_t pxa_event_pool_write(pxa_event_pool_t *pool, uint32_t event_index,
                                  pxa_bytes_t prefix, const pxa_bytes_t *parts,
                                  size_t part_count) {
    const pxa_event_slot_t *event = &pool->slots[event_index];
    uint32_t block = event->first_block;
    size_t offset = 0;
    if (event->contiguous) {
        uint8_t *destination = pool->block_data + (size_t)block * pool->block_size;
        /* A synchronous producer may have filled the reservation in place. */
        if (prefix.data != destination) memcpy(destination, prefix.data, prefix.size);
        destination += prefix.size;
        for (size_t i = 0; i < part_count; ++i) {
            if (parts[i].size == 0) continue;
            if (parts[i].data != destination)
                memcpy(destination, parts[i].data, parts[i].size);
            destination += parts[i].size;
        }
        return PXA_STATUS_OK;
    }
    /* Carry the cursor across parts, including partial blocks and empty parts. */
    for (;;) {
        const uint8_t *source = prefix.data;
        size_t remaining = prefix.size;
        while (remaining != 0) {
            if (block == PXA_EVENT_INDEX_NONE) return PXA_STATUS_INTERNAL;
            uint8_t *start = pool->block_data + (size_t)block * pool->block_size + offset;
            size_t available = block_span(pool, &block, offset, remaining);
            size_t copied = remaining < available ? remaining : available;
            memcpy(start, source, copied);
            source += copied;
            remaining -= copied;
            if (copied == available) {
                block = pool->block_next[block];
                offset = 0;
            } else {
                offset = pool->block_size - (available - copied);
            }
        }
        if (part_count == 0) return PXA_STATUS_OK;
        prefix = *parts++;
        --part_count;
    }
}

void pxa_event_mailbox_append(pxa_event_pool_t *pool,
                              pxa_event_mailbox_t *mailbox,
                              uint32_t event_index) {
    pool->slots[event_index].next_queue = PXA_EVENT_INDEX_NONE;
    if (mailbox->tail == PXA_EVENT_INDEX_NONE) {
        mailbox->head = event_index;
    } else {
        pool->slots[mailbox->tail].next_queue = event_index;
    }
    mailbox->tail = event_index;
    mailbox->count++;
}

void pxa_event_mailbox_clear(pxa_event_pool_t *pool,
                             pxa_event_mailbox_t *mailbox) {
    uint32_t index;
    if (pool == NULL || mailbox == NULL) return;
    index = mailbox->head;
    while (index != PXA_EVENT_INDEX_NONE) {
        uint32_t next = pool->slots[index].next_queue;
        pxa_event_pool_release(pool, index);
        index = next;
    }
    pxa_event_mailbox_init(mailbox);
}

static pxa_status_t event_mailbox_post_parts(
    pxa_event_pool_t *pool, pxa_event_mailbox_t *mailbox,
    uint32_t owner_index, uint16_t mailbox_capacity,
    uint16_t reliable_reserve, pxa_bytes_t prefix,
    const pxa_bytes_t *parts, size_t part_count, size_t message_size, uint8_t reliable,
    uint64_t coalesce_key) {
    uint32_t event_index;
    uint32_t existing = PXA_EVENT_INDEX_NONE;
    uint32_t previous = PXA_EVENT_INDEX_NONE;
    uint16_t transient_limit;
    pxa_status_t status;
    if (pool == NULL || mailbox == NULL || prefix.data == NULL ||
        prefix.size == 0 || prefix.size > PXA_MAX_CONTROL_MESSAGE ||
        (parts == NULL && part_count != 0) ||
        reliable_reserve > mailbox_capacity) {
        return PXA_STATUS_INVALID_ARGUMENT;
    }
    /* Both callers validate the complete size before reserving a slot. */
    if (!reliable) {
        uint32_t scan;
        if (coalesce_key == 0) return PXA_STATUS_INVALID_ARGUMENT;
        scan = mailbox->head;
        while (scan != PXA_EVENT_INDEX_NONE) {
            pxa_event_slot_t *event = &pool->slots[scan];
            if (!event->reliable && event->coalesce_key == coalesce_key) {
                existing = scan;
                break;
            }
            previous = scan;
            scan = event->next_queue;
        }
        transient_limit = mailbox_capacity - reliable_reserve;
        if (existing == PXA_EVENT_INDEX_NONE &&
            mailbox->count >= transient_limit) {
            return PXA_STATUS_BUSY;
        }
    } else if (mailbox->count >= mailbox_capacity) {
        return PXA_STATUS_BUSY;
    }
    status = pxa_event_pool_allocate(pool, owner_index, message_size, reliable,
                                     coalesce_key, &event_index);
    if (status != PXA_STATUS_OK) return status;
    status = pxa_event_pool_write(pool, event_index, prefix, parts, part_count);
    if (status != PXA_STATUS_OK) {
        pxa_event_pool_release(pool, event_index);
        return status;
    }
    if (existing != PXA_EVENT_INDEX_NONE) {
        pxa_event_slot_t *old = &pool->slots[existing];
        pool->slots[event_index].next_queue = old->next_queue;
        if (previous == PXA_EVENT_INDEX_NONE) {
            mailbox->head = event_index;
        } else {
            pool->slots[previous].next_queue = event_index;
        }
        if (mailbox->tail == existing) mailbox->tail = event_index;
        pxa_event_pool_release(pool, existing);
    } else {
        pxa_event_mailbox_append(pool, mailbox, event_index);
    }
    return PXA_STATUS_OK;
}

pxa_status_t pxa_event_mailbox_post(
    pxa_event_pool_t *pool, pxa_event_mailbox_t *mailbox,
    uint32_t owner_index, uint16_t mailbox_capacity,
    uint16_t reliable_reserve, const void *message, size_t message_size,
    uint8_t reliable, uint64_t coalesce_key) {
    pxa_bytes_t part = {(const uint8_t *)message, message_size};
    return event_mailbox_post_parts(
        pool, mailbox, owner_index, mailbox_capacity, reliable_reserve,
        part, NULL, 0, message_size, reliable, coalesce_key);
}

pxa_status_t pxa_event_mailbox_peek(const pxa_event_pool_t *pool,
                                    const pxa_event_mailbox_t *mailbox,
                                    pxa_event_view_t *output) {
    const pxa_event_slot_t *event;
    if (pool == NULL || mailbox == NULL || output == NULL) {
        return PXA_STATUS_INVALID_ARGUMENT;
    }
    if (mailbox->head == PXA_EVENT_INDEX_NONE) return PXA_STATUS_WOULD_BLOCK;
    event = &pool->slots[mailbox->head];
    output->token = pxa_internal_event_token_encode(mailbox->head,
                                                    event->generation);
    output->size = event->size;
    output->coalesce_key = event->coalesce_key;
    output->reliable = event->reliable;
    return PXA_STATUS_OK;
}

pxa_status_t pxa_event_pool_read(const pxa_event_pool_t *pool,
                                 pxa_event_token_t token, size_t offset,
                                 void *output, size_t capacity,
                                 size_t *read_size) {
    const pxa_event_slot_t *event;
    if (pool == NULL || read_size == NULL ||
        (output == NULL && capacity != 0)) {
        return PXA_STATUS_INVALID_ARGUMENT;
    }
    *read_size = 0;
    event = find_event(pool, token, NULL);
    if (event == NULL) return PXA_STATUS_NOT_FOUND;
    if (offset > event->size) return PXA_STATUS_INVALID_ARGUMENT;
    *read_size = event_copy(pool, event, offset, output, capacity);
    return PXA_STATUS_OK;
}

pxa_status_t pxa_event_mailbox_pop(pxa_event_pool_t *pool,
                                   pxa_event_mailbox_t *mailbox,
                                   void *output, size_t capacity,
                                   size_t *event_size) {
    uint32_t event_index;
    const pxa_event_slot_t *event;
    if (pool == NULL || mailbox == NULL || event_size == NULL ||
        (output == NULL && capacity != 0)) {
        return PXA_STATUS_INVALID_ARGUMENT;
    }
    *event_size = 0;
    event_index = mailbox->head;
    if (event_index == PXA_EVENT_INDEX_NONE) return PXA_STATUS_WOULD_BLOCK;
    event = &pool->slots[event_index];
    if (capacity < event->size) {
        *event_size = event->size;
        return PXA_STATUS_RESOURCE_LIMIT;
    }
    *event_size = event_copy(pool, event, 0, output, capacity);
    mailbox->head = event->next_queue;
    if (mailbox->head == PXA_EVENT_INDEX_NONE) {
        mailbox->tail = PXA_EVENT_INDEX_NONE;
    }
    if (mailbox->count != 0) mailbox->count--;
    pxa_event_pool_release(pool, event_index);
    return PXA_STATUS_OK;
}

pxa_status_t pxa_event_mailbox_consume(pxa_event_pool_t *pool,
                                       pxa_event_mailbox_t *mailbox,
                                       uint32_t owner_index,
                                       pxa_event_token_t token) {
    uint32_t event_index;
    const pxa_event_slot_t *event;
    if (pool == NULL || mailbox == NULL) return PXA_STATUS_INVALID_ARGUMENT;
    event = find_event(pool, token, &event_index);
    if (event == NULL || event_index != mailbox->head ||
        event->owner_index != owner_index) {
        return PXA_STATUS_NOT_FOUND;
    }
    mailbox->head = event->next_queue;
    if (mailbox->head == PXA_EVENT_INDEX_NONE) {
        mailbox->tail = PXA_EVENT_INDEX_NONE;
    }
    if (mailbox->count != 0) mailbox->count--;
    pxa_event_pool_release(pool, event_index);
    return PXA_STATUS_OK;
}

pxa_status_t pxa_event_post(pxa_runtime_t *runtime,
                            pxa_component_t component_ref,
                            const void *message, size_t message_size,
                            uint8_t reliable, uint64_t coalesce_key) {
    uint32_t component_index;
    pxa_component_slot_t *component;
    pxa_wire_view_t decoded;
    if (!pxa_wire_decode((const uint8_t *)message, message_size,
                         PXA_MAX_CONTROL_MESSAGE, &decoded)) {
        return PXA_STATUS_INVALID_ARGUMENT;
    }
    component = pxa_runtime_find_component(runtime, component_ref,
                                           &component_index);
    if (component == NULL) return PXA_STATUS_NOT_FOUND;
    if (component->state != PXA_COMPONENT_RUNNING) return PXA_STATUS_BAD_STATE;
    return pxa_event_mailbox_post(
        &runtime->event_pool, &component->mailbox, component_index,
        runtime->limits.mailbox_capacity,
        runtime->limits.reliable_event_reserve, message, message_size,
        reliable, coalesce_key);
}

pxa_status_t pxa_event_post_message(
    pxa_runtime_t *runtime, pxa_component_t component_ref, uint16_t service,
    uint16_t opcode, pxa_request_token_t request_token, pxa_bytes_t payload,
    uint8_t reliable, uint64_t coalesce_key) {
    return pxa_event_post_messagev(
        runtime, component_ref, service, opcode, request_token, &payload, 1,
        reliable, coalesce_key);
}

pxa_status_t pxa_event_post_messagev(
    pxa_runtime_t *runtime, pxa_component_t component_ref, uint16_t service,
    uint16_t opcode, pxa_request_token_t request_token, const pxa_bytes_t *payload_parts,
    size_t payload_part_count, uint8_t reliable, uint64_t coalesce_key) {
    uint8_t envelope[PXA_ENVELOPE_SIZE];
    uint32_t component_index;
    pxa_component_slot_t *component;
    size_t payload_size = 0;
    size_t index;
    if (payload_parts == NULL && payload_part_count != 0)
        return PXA_STATUS_INVALID_ARGUMENT;
    for (index = 0; index < payload_part_count; ++index) {
        if ((payload_parts[index].data == NULL &&
             payload_parts[index].size != 0) ||
            payload_parts[index].size >
                PXA_MAX_CONTROL_MESSAGE - PXA_ENVELOPE_SIZE - payload_size) {
            return PXA_STATUS_INVALID_ARGUMENT;
        }
        payload_size += payload_parts[index].size;
    }
    component = pxa_runtime_find_component(runtime, component_ref,
                                           &component_index);
    if (component == NULL) return PXA_STATUS_NOT_FOUND;
    if (component->state != PXA_COMPONENT_RUNNING) return PXA_STATUS_BAD_STATE;
    pxa_wire_generated_store_u16(envelope, service);
    pxa_wire_generated_store_u16(envelope + 2, opcode);
    pxa_wire_generated_store_u64(envelope + PXA_WIRE_REQUEST_TOKEN_OFFSET, request_token);
    pxa_wire_generated_store_u32(envelope + PXA_WIRE_PAYLOAD_LEN_OFFSET, (uint32_t)payload_size);
    pxa_wire_generated_store_u32(envelope + PXA_WIRE_FLAGS_OFFSET, 0);
    return event_mailbox_post_parts(
        &runtime->event_pool, &component->mailbox, component_index,
        runtime->limits.mailbox_capacity,
        runtime->limits.reliable_event_reserve,
        (pxa_bytes_t){envelope, sizeof(envelope)}, payload_parts,
        payload_part_count, sizeof(envelope) + payload_size, reliable, coalesce_key);
}

pxa_status_t pxa_event_peek(const pxa_runtime_t *runtime,
                            pxa_component_t component_ref,
                            pxa_event_view_t *output) {
    const pxa_component_slot_t *component;
    if (output == NULL) return PXA_STATUS_INVALID_ARGUMENT;
    memset(output, 0, sizeof(*output));
    component = pxa_runtime_find_component_const(runtime, component_ref, NULL);
    if (component == NULL) return PXA_STATUS_NOT_FOUND;
    if (component->state != PXA_COMPONENT_RUNNING) return PXA_STATUS_BAD_STATE;
    return pxa_event_mailbox_peek(&runtime->event_pool, &component->mailbox,
                                  output);
}

pxa_status_t pxa_event_read(const pxa_runtime_t *runtime,
                            pxa_event_token_t token, size_t offset,
                            void *output, size_t capacity, size_t *read_size) {
    if (read_size == NULL || (output == NULL && capacity != 0)) {
        return PXA_STATUS_INVALID_ARGUMENT;
    }
    *read_size = 0;
    if (!pxa_runtime_is_valid(runtime)) return PXA_STATUS_NOT_FOUND;
    return pxa_event_pool_read(&runtime->event_pool, token, offset, output,
                               capacity, read_size);
}

pxa_status_t pxa_event_pop(pxa_runtime_t *runtime,
                           pxa_component_t component_ref, void *output,
                           size_t capacity, size_t *event_size) {
    uint32_t component_index, event_index, request_index;
    pxa_component_slot_t *component;
    pxa_status_t status;
    if (event_size == NULL || (output == NULL && capacity != 0)) {
        return PXA_STATUS_INVALID_ARGUMENT;
    }
    *event_size = 0;
    component = pxa_runtime_find_component(runtime, component_ref,
                                           &component_index);
    if (component == NULL) return PXA_STATUS_NOT_FOUND;
    if (component->state != PXA_COMPONENT_RUNNING) return PXA_STATUS_BAD_STATE;
    event_index = component->mailbox.head;
    request_index = event_index != PXA_EVENT_INDEX_NONE
        ? runtime->event_pool.slots[event_index].link.completion_request : PXA_EVENT_INDEX_NONE;
    status = pxa_event_mailbox_pop(&runtime->event_pool, &component->mailbox,
                                   output, capacity, event_size);
    if (status != PXA_STATUS_OK) return status;
    if (request_index != PXA_EVENT_INDEX_NONE)
        pxa_request_table_delivered(&runtime->requests, &component->requests,
            component_index, request_index, event_index, &runtime->event_pool);
    if (component->requests.completion_head != PXA_REQUEST_INDEX_NONE)
        pxa_request_table_flush(
            &runtime->requests, &component->requests,
            &runtime->event_pool, &component->mailbox,
            runtime->limits.mailbox_capacity);
    return PXA_STATUS_OK;
}

pxa_status_t pxa_event_consume(pxa_runtime_t *runtime,
                               pxa_component_t component_ref,
                               pxa_event_token_t token) {
    uint32_t component_index, event_index, request_index;
    pxa_component_slot_t *component = pxa_runtime_find_component(
        runtime, component_ref, &component_index);
    pxa_status_t status;
    if (component == NULL) return PXA_STATUS_NOT_FOUND;
    if (component->state != PXA_COMPONENT_RUNNING) return PXA_STATUS_BAD_STATE;
    /* Capture the internal association before the event returns to its pool. */
    event_index = component->mailbox.head;
    request_index = event_index != PXA_EVENT_INDEX_NONE
        ? runtime->event_pool.slots[event_index].link.completion_request : PXA_EVENT_INDEX_NONE;
    status = pxa_event_mailbox_consume(&runtime->event_pool,
                                       &component->mailbox, component_index,
                                       token);
    if (status != PXA_STATUS_OK) return status;
    if (request_index != PXA_EVENT_INDEX_NONE)
        pxa_request_table_delivered(&runtime->requests, &component->requests,
            component_index, request_index, event_index, &runtime->event_pool);
    if (component->requests.completion_head != PXA_REQUEST_INDEX_NONE)
        pxa_request_table_flush(
            &runtime->requests, &component->requests,
            &runtime->event_pool, &component->mailbox,
            runtime->limits.mailbox_capacity);
    return PXA_STATUS_OK;
}
