/* Unit tests for the queue logic. Build and run with: make test */
#include <stdio.h>
#include <string.h>
#include "queue.h"

static int failures = 0;
#define CHECK(cond) do { \
    if (!(cond)) { printf("FAIL %s:%d  %s\n", __func__, __LINE__, #cond); failures++; } \
} while (0)

static int next_is(access_control_system_t *sys, const char *id, const char *source) {
    const char *from = NULL;
    vehicle_t *v = acs_process_next(sys, &from);
    return v && strcmp(v->vehicle_id, id) == 0 && strcmp(from, source) == 0;
}

static void test_emergency_goes_first(void) {
    access_control_system_t sys;
    acs_init(&sys);
    acs_add_vehicle(&sys, "STAFF-1", "Staff");
    acs_add_vehicle(&sys, "AMB-1", "Ambulance");
    acs_add_vehicle(&sys, "VIS-1", "Visitor");
    acs_add_vehicle(&sys, "POL-1", "Police");
    CHECK(next_is(&sys, "AMB-1", "emergency"));
    CHECK(next_is(&sys, "POL-1", "emergency"));
    CHECK(next_is(&sys, "STAFF-1", "standard"));
    /* An emergency arriving late still jumps ahead of waiting vehicles. */
    acs_add_vehicle(&sys, "FIRE-1", "Fire Truck");
    CHECK(next_is(&sys, "FIRE-1", "emergency"));
    CHECK(next_is(&sys, "VIS-1", "standard"));
    acs_free(&sys);
}

static void test_empty(void) {
    access_control_system_t sys;
    const char *from = "unset";
    acs_init(&sys);
    CHECK(acs_process_next(&sys, &from) == NULL);
    CHECK(from == NULL);
    /* The queue must still work after being fully drained. */
    acs_add_vehicle(&sys, "A", "Staff");
    CHECK(next_is(&sys, "A", "standard"));
    CHECK(queue_size(&sys.standard) == 0);
    acs_add_vehicle(&sys, "B", "Staff");
    CHECK(next_is(&sys, "B", "standard"));
    acs_free(&sys);
}

static void test_history_is_capped(void) {
    access_control_system_t sys;
    char id[MAX_ID_LEN];
    acs_init(&sys);
    for (int i = 0; i < MAX_HISTORY + 10; i++) {
        snprintf(id, sizeof(id), "V-%d", i);
        acs_add_vehicle(&sys, id, "Visitor");
        acs_process_next(&sys, NULL);
    }
    CHECK(queue_size(&sys.processed) == MAX_HISTORY);
    CHECK(strcmp(sys.processed.head->vehicle_id, "V-10") == 0);
    acs_free(&sys);
}

static void test_bad_input(void) {
    queue_t q;
    queue_init(&q);
    CHECK(queue_enqueue(&q, NULL, "Staff") == -1);
    CHECK(queue_enqueue(&q, "A", NULL) == -1);
    CHECK(queue_dequeue(&q) == NULL);
    CHECK(!is_emergency_type("Staff"));
    CHECK(!is_emergency_type(NULL));
    queue_free(&q);
}

int main(void) {
    test_emergency_goes_first();
    test_empty();
    test_history_is_capped();
    test_bad_input();
    if (failures == 0) printf("All queue tests passed\n");
    return failures != 0;
}
