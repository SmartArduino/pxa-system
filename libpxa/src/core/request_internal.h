#ifndef PXA_CORE_REQUEST_TABLE_H
#define PXA_CORE_REQUEST_TABLE_H

#include <stddef.h>
#include <stdint.h>

#include "core/event_internal.h"

#define PXA_REQUEST_INDEX_NONE UINT16_MAX

typedef struct {
    pxa_authority_t authority;
    uint64_t identity;
    pxa_request_token_t request_token;
    /* A free slot has no owner. A reservation is consumed before the
     * completion is linked, so these states never need both fields. */
    union { uint16_t next_free; uint16_t owner_next; } link;
    union { uint16_t capacity; uint16_t next; } completion;
    uint16_t hash_next;
    uint16_t completion_event;
    uint16_t owner_index;
    uint16_t service;
    uint16_t opcode;
    uint8_t occupied : 1;
    uint8_t committed : 1;
    uint8_t cancelling : 1;
    uint8_t completion_queued : 1;
    uint8_t completion_reserved : 1;
    uint8_t completion_in_mailbox : 1;
} pxa_request_slot_t;

typedef struct {
    uint16_t request_head;
    uint16_t completion_head;
    uint16_t completion_tail;
    uint16_t count;
} pxa_request_owner_t;

typedef struct {
    pxa_request_slot_t *slots;
    uint64_t next_identity;
    uint16_t *buckets;
    uint16_t free_head;
    uint32_t buckets_per_owner;
    uint16_t capacity;
    uint16_t owner_capacity;
    uint16_t count;
    uint16_t peak;
} pxa_request_table_t;

/* For synchronous producers only. Never retain this pointer or re-enter
 * the runtime while writing. NULL means the reservation is fragmented or
 * unavailable. Complete the request with the same buffer and actual length. */
uint8_t *pxa_request_borrow_completion(pxa_runtime_t *runtime,
                                       pxa_component_t component,
                                       pxa_request_token_t token, size_t capacity);

uint32_t pxa_request_table_bucket_count(uint16_t per_owner_capacity);
void pxa_request_table_init(pxa_request_table_t *table,
                            pxa_request_slot_t *slots, uint16_t capacity,
                            uint16_t *buckets, uint32_t buckets_per_owner,
                            uint16_t owner_capacity);
void pxa_request_owner_init(pxa_request_owner_t *owner);
uint16_t pxa_request_owner_count(const pxa_request_owner_t *owner);

pxa_status_t pxa_request_table_begin(
    pxa_request_table_t *table, pxa_request_owner_t *owner,
    uint32_t owner_index, uint16_t per_owner_capacity, pxa_request_token_t request_token,
    uint16_t service, uint16_t opcode, pxa_authority_t authority);
pxa_status_t pxa_request_table_reserve_completion(
    pxa_request_table_t *table, pxa_request_owner_t *owner,
    uint32_t owner_index, pxa_event_pool_t *event_pool,
    pxa_request_token_t request_token, size_t payload_capacity);
pxa_status_t pxa_request_table_commit(pxa_request_table_t *table,
                                      uint32_t owner_index,
                                      pxa_request_token_t request_token);
pxa_status_t pxa_request_table_cancel(
    pxa_request_table_t *table, pxa_request_owner_t *owner,
    uint32_t owner_index, pxa_event_pool_t *event_pool,
    pxa_event_mailbox_t *mailbox, uint16_t mailbox_capacity,
    pxa_request_token_t request_token);
void pxa_request_table_revoke_authority(
    pxa_request_table_t *table, pxa_request_owner_t *owner,
    pxa_event_pool_t *event_pool,
    pxa_event_mailbox_t *mailbox, uint16_t mailbox_capacity,
    pxa_authority_t authority);
void pxa_request_table_flush(pxa_request_table_t *table,
                             pxa_request_owner_t *owner,
                             pxa_event_pool_t *event_pool,
                             pxa_event_mailbox_t *mailbox,
                             uint16_t mailbox_capacity);
/* Completion reservation and token remain live until the mailbox event is
 * taken. This replaces adapter-local duplicate-token tables. */
void pxa_request_table_delivered(pxa_request_table_t *table,
    pxa_request_owner_t *owner, uint32_t owner_index,
    uint32_t request_index, uint32_t event_index, pxa_event_pool_t *event_pool);
void pxa_request_table_clear_owner(pxa_request_table_t *table,
                                   pxa_request_owner_t *owner,
                                   uint32_t owner_index,
                                   pxa_event_pool_t *event_pool);

#endif
