#include <assert.h>
#include <stdlib.h>
#include <string.h>

#include "pxsys/window.h"

typedef struct {
    size_t calls;
    pxsys_window_snapshot_t last;
} observer_t;

static void* allocate(void* context, size_t size) {
    void* memory = malloc(size);
    if (memory != NULL) {
        (*(size_t*)context)++;
        memset(memory, 0xa5, size);
    }
    return memory;
}

static void release(void* context, void* memory) {
    (*(size_t*)context)--;
    free(memory);
}

static void changed(void* context, const pxsys_window_snapshot_t* snapshot) {
    observer_t* observer = (observer_t*)context;
    observer->calls++;
    observer->last = *snapshot;
}

int main(void) {
    pxsys_window_service_config_t config;
    pxsys_window_snapshot_t initial;
    pxsys_window_snapshot_t next;
    pxsys_window_service_t* service = NULL;
    observer_t observer = {0}, second = {0}, third = {0};
    size_t allocations = 0;

    pxsys_window_service_config_init(&config);
    config.allocator.context = &allocations;
    config.allocator.allocate = allocate;
    config.allocator.release = release;
    pxsys_window_snapshot_init(&initial);
    config.max_observers = SIZE_MAX / (sizeof(void*) + sizeof(pxsys_window_changed_fn));
    assert(pxsys_window_service_create(&config, &initial, &service) ==
           PXSYS_STATUS_INVALID_ARGUMENT);
    assert(service == NULL && allocations == 0);
    config.max_observers = 2;
    assert(pxsys_window_service_create(&config, &initial, &service) ==
           PXSYS_STATUS_OK);
    assert(allocations == 1);
    assert(pxsys_window_service_subscribe(service, &observer, changed) ==
           PXSYS_STATUS_OK);
    assert(observer.calls == 1 && observer.last.edge_to_edge);

    next = initial;
    next.status_bar_mode = PXSYS_WINDOW_BAR_TRANSIENT;
    next.navigation_bar_mode = PXSYS_WINDOW_BAR_TRANSIENT;
    assert(pxsys_window_service_update(service, &next) == PXSYS_STATUS_OK);
    assert(observer.calls == 2 && observer.last.generation == 2);
    assert(pxsys_window_service_update(service, &next) == PXSYS_STATUS_OK);
    assert(observer.calls == 2);
    next.keep_screen_on = 1;
    assert(pxsys_window_service_update(service, &next) == PXSYS_STATUS_OK);
    assert(observer.calls == 3 && observer.last.keep_screen_on);
    next.keep_screen_on = 2;
    assert(pxsys_window_service_update(service, &next) == PXSYS_STATUS_INVALID_ARGUMENT);
    assert(observer.calls == 3 && observer.last.keep_screen_on);
    next.keep_screen_on = 0;
    assert(pxsys_window_service_update(service, &next) == PXSYS_STATUS_OK);
    assert(observer.calls == 4 && !observer.last.keep_screen_on);
    assert(pxsys_window_service_unsubscribe(service, &observer, changed) ==
           PXSYS_STATUS_OK);
    assert(pxsys_window_service_subscribe(service, &observer, changed) == PXSYS_STATUS_OK);
    assert(pxsys_window_service_subscribe(service, &second, changed) == PXSYS_STATUS_OK);
    assert(pxsys_window_service_subscribe(service, &third, changed) == PXSYS_STATUS_RESOURCE_LIMIT);
    assert(pxsys_window_service_unsubscribe(service, &observer, changed) == PXSYS_STATUS_OK);
    assert(pxsys_window_service_subscribe(service, &second, changed) == PXSYS_STATUS_ALREADY_EXISTS);
    assert(pxsys_window_service_subscribe(service, &third, changed) == PXSYS_STATUS_OK);
    next.keep_screen_on = 1;
    assert(pxsys_window_service_update(service, &next) == PXSYS_STATUS_OK);
    assert(observer.calls == 5 && second.calls == 2 && third.calls == 2);
    assert(pxsys_window_service_unsubscribe(service, &third, changed) == PXSYS_STATUS_OK);
    assert(pxsys_window_service_unsubscribe(service, &second, changed) == PXSYS_STATUS_OK);
    assert(pxsys_window_service_subscribe(service, &observer, changed) == PXSYS_STATUS_OK);
    assert(pxsys_window_service_destroy(service) == PXSYS_STATUS_OK);
    assert(allocations == 0);
    return 0;
}
