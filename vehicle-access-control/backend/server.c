#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "mongoose.h"
#include "queue.h"

#define CORS_HEADERS                              \
    "Content-Type: application/json\r\n"          \
    "Access-Control-Allow-Origin: *\r\n"           \
    "Access-Control-Allow-Methods: GET, POST, OPTIONS\r\n" \
    "Access-Control-Allow-Headers: Content-Type\r\n"

/* Appends one vehicle as a JSON object onto buf. Bounds-checked via
 * snprintf's return-length accounting so a long queue can't overflow it. */
static void append_vehicle_json(char *buf, size_t bufsz, const vehicle_t *v, int is_first) {
    size_t len = strlen(buf);
    if (len >= bufsz) return;
    snprintf(buf + len, bufsz - len,
             "%s{\"vehicle_id\":\"%s\",\"vehicle_type\":\"%s\",\"timestamp\":%ld}",
             is_first ? "" : ",", v->vehicle_id, v->vehicle_type, (long) v->timestamp);
}

/* Serializes a whole queue into a JSON array string, e.g.
 * [{"vehicle_id":"LND-224-XA","vehicle_type":"Staff","timestamp":1753000000}] */
static void serialize_queue(const queue_t *q, char *buf, size_t bufsz) {
    buf[0] = '\0';
    strncat(buf, "[", bufsz - 1);
    int first = 1;
    for (vehicle_t *cur = q->head; cur; cur = cur->next) {
        append_vehicle_json(buf, bufsz, cur, first);
        first = 0;
    }
    strncat(buf, "]", bufsz - strlen(buf) - 1);
}

/* Same idea, but for /history: includes which tier the vehicle came from
 * and when it was let through, not just when it arrived. */
static void append_processed_json(char *buf, size_t bufsz, const vehicle_t *v, int is_first) {
    size_t len = strlen(buf);
    if (len >= bufsz) return;
    snprintf(buf + len, bufsz - len,
             "%s{\"vehicle_id\":\"%s\",\"vehicle_type\":\"%s\",\"source_queue\":\"%s\","
             "\"queued_at\":%ld,\"processed_at\":%ld}",
             is_first ? "" : ",", v->vehicle_id, v->vehicle_type, v->source_queue,
             (long) v->timestamp, (long) v->processed_at);
}

static void serialize_processed_queue(const queue_t *q, char *buf, size_t bufsz) {
    buf[0] = '\0';
    strncat(buf, "[", bufsz - 1);
    int first = 1;
    /* Walk newest-first so the dashboard doesn't have to reverse it. */
    /* (processed is small — MAX_HISTORY entries — so an array pass is fine.) */
    size_t n = queue_size(q);
    if (n > 0) {
        const vehicle_t **stack = malloc(n * sizeof(vehicle_t *));
        if (stack) {
            size_t i = 0;
            for (vehicle_t *cur = q->head; cur; cur = cur->next) stack[i++] = cur;
            for (size_t j = n; j > 0; j--) {
                append_processed_json(buf, bufsz, stack[j - 1], first);
                first = 0;
            }
            free(stack);
        }
    }
    strncat(buf, "]", bufsz - strlen(buf) - 1);
}

/* GET /queues -> current contents of both tiers, for the dashboard to
 * render its two columns and to resync after a reload. */
static void handle_queues(struct mg_connection *c, access_control_system_t *sys) {
    char emergency_json[4096];
    char standard_json[4096];
    char body[8300];

    serialize_queue(&sys->emergency, emergency_json, sizeof(emergency_json));
    serialize_queue(&sys->standard, standard_json, sizeof(standard_json));
    snprintf(body, sizeof(body), "{\"emergency\":%s,\"standard\":%s}", emergency_json, standard_json);

    mg_http_reply(c, 200, CORS_HEADERS, "%s", body);
}

/* GET /history -> the last MAX_HISTORY vehicles that were let through,
 * newest first. */
static void handle_history(struct mg_connection *c, access_control_system_t *sys) {
    char processed_json[8192];
    char body[8300];

    serialize_processed_queue(&sys->processed, processed_json, sizeof(processed_json));
    snprintf(body, sizeof(body), "{\"processed\":%s}", processed_json);

    mg_http_reply(c, 200, CORS_HEADERS, "%s", body);
}

/* POST /add-vehicle  { "vehicle_id": "...", "vehicle_type": "..." }
 * Routes into the emergency or standard queue based on vehicle_type. */
static void handle_add_vehicle(struct mg_connection *c, struct mg_http_message *hm,
                                access_control_system_t *sys) {
    char *vehicle_id = mg_json_get_str(hm->body, "$.vehicle_id");
    char *vehicle_type = mg_json_get_str(hm->body, "$.vehicle_type");

    if (!vehicle_id || !vehicle_type || vehicle_id[0] == '\0' || vehicle_type[0] == '\0') {
        mg_http_reply(c, 400, CORS_HEADERS, "{\"error\":\"vehicle_id and vehicle_type are required\"}");
        mg_free(vehicle_id);
        mg_free(vehicle_type);
        return;
    }

    if (acs_add_vehicle(sys, vehicle_id, vehicle_type) != 0) {
        mg_http_reply(c, 500, CORS_HEADERS, "{\"error\":\"failed to queue vehicle\"}");
    } else {
        const char *queue_name = is_emergency_type(vehicle_type) ? "emergency" : "standard";
        mg_http_reply(c, 200, CORS_HEADERS,
                      "{\"status\":\"queued\",\"queue\":\"%s\",\"vehicle_id\":\"%s\"}",
                      queue_name, vehicle_id);
    }

    mg_free(vehicle_id);
    mg_free(vehicle_type);
}

/* POST /dequeue -> pulls the next vehicle: emergency tier first, then
 * standard. This is the ONLY place the priority rule is enforced. */
static void handle_dequeue(struct mg_connection *c, access_control_system_t *sys) {
    const char *source_queue = NULL;
    vehicle_t *v = acs_process_next(sys, &source_queue);

    if (!v) {
        mg_http_reply(c, 200, CORS_HEADERS, "{\"vehicle_id\":null,\"message\":\"both queues empty\"}");
        return;
    }

    mg_http_reply(c, 200, CORS_HEADERS,
                  "{\"vehicle_id\":\"%s\",\"vehicle_type\":\"%s\",\"source_queue\":\"%s\",\"timestamp\":%ld}",
                  v->vehicle_id, v->vehicle_type, source_queue, (long) v->timestamp);
    /* No free() here — acs_process_next() already moved this node into
     * sys->processed. Freeing it here would be a use-after-free the next
     * time /history or /queues walks that list. */
}

static void event_handler(struct mg_connection *c, int ev, void *ev_data) {
    if (ev != MG_EV_HTTP_MSG) return;

    struct mg_http_message *hm = (struct mg_http_message *) ev_data;
    access_control_system_t *sys = (access_control_system_t *) c->fn_data;

    if (mg_match(hm->method, mg_str("OPTIONS"), NULL)) {
        mg_http_reply(c, 204, CORS_HEADERS, ""); /* CORS preflight */
    } else if (mg_match(hm->method, mg_str("POST"), NULL) && mg_match(hm->uri, mg_str("/add-vehicle"), NULL)) {
        handle_add_vehicle(c, hm, sys);
    } else if (mg_match(hm->method, mg_str("POST"), NULL) && mg_match(hm->uri, mg_str("/dequeue"), NULL)) {
        handle_dequeue(c, sys);
    } else if (mg_match(hm->method, mg_str("GET"), NULL) && mg_match(hm->uri, mg_str("/queues"), NULL)) {
        handle_queues(c, sys);
    } else if (mg_match(hm->method, mg_str("GET"), NULL) && mg_match(hm->uri, mg_str("/history"), NULL)) {
        handle_history(c, sys);
    } else {
        mg_http_reply(c, 404, CORS_HEADERS, "{\"error\":\"not found\"}");
    }
}

int main(void) {
    access_control_system_t sys;
    acs_init(&sys);

    struct mg_mgr mgr;
    mg_mgr_init(&mgr);
    mg_http_listen(&mgr, "http://0.0.0.0:8080", event_handler, &sys);

    printf("Gate console backend listening on http://localhost:8080\n");
    for (;;) {
        mg_mgr_poll(&mgr, 1000);
    }

    mg_mgr_free(&mgr); /* unreachable in this simple loop, shown for completeness */
    acs_free(&sys);
    return 0;
}
