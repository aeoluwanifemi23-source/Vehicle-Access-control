#ifndef QUEUE_H
#define QUEUE_H

#include <stddef.h>
#include <time.h>

#define MAX_ID_LEN     32
#define MAX_TYPE_LEN   32
#define MAX_SOURCE_LEN 16
#define MAX_WAITING    500 /* most vehicles allowed to wait at once */
#define MAX_HISTORY    50  /* oldest processed entries are trimmed past this */

/* A single vehicle waiting for access. Nodes in a singly linked list. */
typedef struct vehicle {
    char vehicle_id[MAX_ID_LEN];
    char vehicle_type[MAX_TYPE_LEN];
    time_t timestamp;            /* when it was enqueued (seconds since epoch) */
    time_t processed_at;         /* 0 until it's been let through; set by acs_process_next */
    char source_queue[MAX_SOURCE_LEN]; /* "emergency" or "standard" once processed */
    struct vehicle *next;
} vehicle_t;

/* A plain FIFO queue. The "priority" comes from which queue a vehicle
 * lands in (see acs_add_vehicle), not from ordering within the queue. */
typedef struct {
    vehicle_t *head;
    vehicle_t *tail;
    size_t count;
} queue_t;

/* The full access-control system: two waiting queues plus a capped log of
 * everyone who's already been let through. */
typedef struct {
    queue_t emergency;
    queue_t standard;
    queue_t processed;   /* history — oldest trimmed once it exceeds MAX_HISTORY */
} access_control_system_t;

/* Queue primitives */
void        queue_init(queue_t *q);
int         queue_enqueue(queue_t *q, const char *vehicle_id, const char *vehicle_type);
vehicle_t  *queue_dequeue(queue_t *q); /* caller owns and must free() the returned node */
void        queue_append_node(queue_t *q, vehicle_t *node); /* attach an existing node at the tail */
void        queue_trim_front(queue_t *q, size_t max);       /* frees oldest nodes past max count */
void        queue_free(queue_t *q);    /* frees all remaining nodes */
size_t      queue_size(const queue_t *q);

/* System-level operations */
void        acs_init(access_control_system_t *sys);
int         acs_add_vehicle(access_control_system_t *sys, const char *vehicle_id, const char *vehicle_type);
/* Dequeues the next vehicle (emergency tier first), stamps processed_at and
 * source_queue on it, and moves it into sys->processed — ownership stays
 * with the system now, so the caller must NOT free() the returned pointer. */
vehicle_t  *acs_process_next(access_control_system_t *sys, const char **source_queue_out);
void        acs_free(access_control_system_t *sys);
int         is_emergency_type(const char *vehicle_type);

#endif /* QUEUE_H */
