#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "queue.h"

/* Vehicle types that must always be routed to the emergency queue.
 * Kept as a simple static table — swap for a config file or DB lookup
 * if the type list needs to grow at runtime. */
static const char *EMERGENCY_TYPES[] = { "Ambulance", "Fire Truck", "Police" };
static const size_t EMERGENCY_TYPES_COUNT = sizeof(EMERGENCY_TYPES) / sizeof(EMERGENCY_TYPES[0]);

int is_emergency_type(const char *vehicle_type) {
    if (!vehicle_type) return 0;
    for (size_t i = 0; i < EMERGENCY_TYPES_COUNT; i++) {
        if (strcmp(vehicle_type, EMERGENCY_TYPES[i]) == 0) return 1;
    }
    return 0;
}

void queue_init(queue_t *q) {
    q->head = NULL;
    q->tail = NULL;
    q->count = 0;
}

size_t queue_size(const queue_t *q) {
    return q->count;
}

/* Enqueue at the tail. Returns 0 on success, -1 on malloc failure or bad
 * input. Truncates ids/types that exceed the fixed buffer instead of
 * overflowing — snprintf enforces the bound. */
int queue_enqueue(queue_t *q, const char *vehicle_id, const char *vehicle_type) {
    if (!q || !vehicle_id || !vehicle_type) return -1;

    vehicle_t *node = malloc(sizeof(vehicle_t));
    if (!node) {
        fprintf(stderr, "queue_enqueue: out of memory\n");
        return -1;
    }

    snprintf(node->vehicle_id, MAX_ID_LEN, "%s", vehicle_id);
    snprintf(node->vehicle_type, MAX_TYPE_LEN, "%s", vehicle_type);
    node->timestamp = time(NULL);
    node->processed_at = 0;
    node->source_queue[0] = '\0';
    node->next = NULL;

    if (q->tail) {
        q->tail->next = node;
    } else {
        q->head = node; /* first element */
    }
    q->tail = node;
    q->count++;
    return 0;
}

/* Attaches an already-allocated node at the tail. Used to move a vehicle
 * between queues (e.g. into the processed/history queue) without a
 * malloc/free round trip. */
void queue_append_node(queue_t *q, vehicle_t *node) {
    if (!q || !node) return;
    node->next = NULL;
    if (q->tail) {
        q->tail->next = node;
    } else {
        q->head = node;
    }
    q->tail = node;
    q->count++;
}

/* Drops the oldest entries until the queue has at most `max` nodes,
 * freeing each one. Keeps a long-running server's history queue bounded
 * instead of growing forever. */
void queue_trim_front(queue_t *q, size_t max) {
    if (!q) return;
    while (q->count > max) {
        vehicle_t *node = queue_dequeue(q);
        free(node);
    }
}

/* Dequeue from the head. Returns NULL if empty. The caller takes
 * ownership of the returned node and is responsible for free()-ing it
 * once done (e.g. after serializing it into an HTTP response). */
vehicle_t *queue_dequeue(queue_t *q) {
    if (!q || !q->head) return NULL;

    vehicle_t *node = q->head;
    q->head = node->next;
    if (!q->head) {
        q->tail = NULL; /* queue is now empty */
    }
    node->next = NULL;
    q->count--;
    return node;
}

/* Frees every remaining node. Safe to call on an already-empty queue. */
void queue_free(queue_t *q) {
    vehicle_t *cur = q->head;
    while (cur) {
        vehicle_t *next = cur->next;
        free(cur);
        cur = next;
    }
    q->head = NULL;
    q->tail = NULL;
    q->count = 0;
}

void acs_init(access_control_system_t *sys) {
    queue_init(&sys->emergency);
    queue_init(&sys->standard);
    queue_init(&sys->processed);
}

/* Routes a new arrival to the correct tier based on vehicle_type. */
int acs_add_vehicle(access_control_system_t *sys, const char *vehicle_id, const char *vehicle_type) {
    queue_t *target = is_emergency_type(vehicle_type) ? &sys->emergency : &sys->standard;
    return queue_enqueue(target, vehicle_id, vehicle_type);
}

/* Core two-tier priority rule: always fully drain the emergency queue
 * before touching the standard queue. Within a tier, service is FIFO.
 * The processed vehicle is stamped and moved into sys->processed rather
 * than freed, so /history has something to report. */
vehicle_t *acs_process_next(access_control_system_t *sys, const char **source_queue_out) {
    vehicle_t *node = NULL;
    const char *source = NULL;

    if (queue_size(&sys->emergency) > 0) {
        node = queue_dequeue(&sys->emergency);
        source = "emergency";
    } else if (queue_size(&sys->standard) > 0) {
        node = queue_dequeue(&sys->standard);
        source = "standard";
    }

    if (source_queue_out) *source_queue_out = source;
    if (!node) return NULL;

    node->processed_at = time(NULL);
    snprintf(node->source_queue, MAX_SOURCE_LEN, "%s", source);

    queue_append_node(&sys->processed, node);
    queue_trim_front(&sys->processed, MAX_HISTORY);

    return node; /* now owned by sys->processed — caller must not free() it */
}

void acs_free(access_control_system_t *sys) {
    queue_free(&sys->emergency);
    queue_free(&sys->standard);
    queue_free(&sys->processed);
}
