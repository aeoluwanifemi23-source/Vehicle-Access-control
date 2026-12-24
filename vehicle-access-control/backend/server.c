#include <signal.h>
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

/* JSON printers for mongoose's %M format. They write straight into the
 * connection's growable buffer, so a long queue is never cut off, and MG_ESC
 * escapes quotes and backslashes in user-supplied text. */
static size_t print_queue(mg_pfn_t out, void *arg, va_list *ap) {
    const queue_t *q = va_arg(*ap, const queue_t *);
    size_t n = mg_xprintf(out, arg, "[");
    for (const vehicle_t *v = q->head; v; v = v->next) {
        n += mg_xprintf(out, arg, "%s{%m:%m,%m:%m,%m:%lld}",
                        v == q->head ? "" : ",",
                        MG_ESC("vehicle_id"), MG_ESC(v->vehicle_id),
                        MG_ESC("vehicle_type"), MG_ESC(v->vehicle_type),
                        MG_ESC("timestamp"), (long long) v->timestamp);
    }
    return n + mg_xprintf(out, arg, "]");
}

/* Same idea for /history, newest first. The history never holds more than
 * MAX_HISTORY entries, so a fixed array of pointers is enough to reverse it. */
static size_t print_history(mg_pfn_t out, void *arg, va_list *ap) {
    const queue_t *q = va_arg(*ap, const queue_t *);
    const vehicle_t *items[MAX_HISTORY];
    size_t count = 0;
    for (const vehicle_t *v = q->head; v && count < MAX_HISTORY; v = v->next) items[count++] = v;

    size_t n = mg_xprintf(out, arg, "[");
    for (size_t i = count; i > 0; i--) {
        const vehicle_t *v = items[i - 1];
        n += mg_xprintf(out, arg, "%s{%m:%m,%m:%m,%m:%m,%m:%lld,%m:%lld}",
                        i == count ? "" : ",",
                        MG_ESC("vehicle_id"), MG_ESC(v->vehicle_id),
                        MG_ESC("vehicle_type"), MG_ESC(v->vehicle_type),
                        MG_ESC("source_queue"), MG_ESC(v->source_queue),
                        MG_ESC("queued_at"), (long long) v->timestamp,
                        MG_ESC("processed_at"), (long long) v->processed_at);
    }
    return n + mg_xprintf(out, arg, "]");
}

/* GET /queues -> current contents of both tiers, for the dashboard to
 * render its two columns and to resync after a reload. */
static void handle_queues(struct mg_connection *c, access_control_system_t *sys) {
    mg_http_reply(c, 200, CORS_HEADERS, "{%m:%M,%m:%M}",
                  MG_ESC("emergency"), print_queue, &sys->emergency,
                  MG_ESC("standard"), print_queue, &sys->standard);
}

/* GET /history -> the last MAX_HISTORY vehicles that were let through,
 * newest first. */
static void handle_history(struct mg_connection *c, access_control_system_t *sys) {
    mg_http_reply(c, 200, CORS_HEADERS, "{%m:%M}",
                  MG_ESC("processed"), print_history, &sys->processed);
}

/* Folder with the built dashboard. Set by the STATIC_DIR environment variable
 * on the hosted site, so one server handles both the pages and the API. */
static const char *s_static_dir = NULL;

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

    /* Reject over-long values: storing a shortened plate would admit the
     * wrong vehicle. */
    if (strlen(vehicle_id) >= MAX_ID_LEN || strlen(vehicle_type) >= MAX_TYPE_LEN) {
        mg_http_reply(c, 400, CORS_HEADERS, "{\"error\":\"vehicle_id and vehicle_type must be at most 31 characters\"}");
        mg_free(vehicle_id);
        mg_free(vehicle_type);
        return;
    }

    /* Stop a flood of requests from using up all the memory. */
    if (queue_size(&sys->emergency) + queue_size(&sys->standard) >= MAX_WAITING) {
        mg_http_reply(c, 503, CORS_HEADERS, "{\"error\":\"The queue is full. Process a vehicle first.\"}");
        mg_free(vehicle_id);
        mg_free(vehicle_type);
        return;
    }

    if (acs_add_vehicle(sys, vehicle_id, vehicle_type) != 0) {
        mg_http_reply(c, 500, CORS_HEADERS, "{\"error\":\"failed to queue vehicle\"}");
    } else {
        const char *queue_name = is_emergency_type(vehicle_type) ? "emergency" : "standard";
        mg_http_reply(c, 200, CORS_HEADERS,
                      "{%m:%m,%m:%m,%m:%m}",
                      MG_ESC("status"), MG_ESC("queued"),
                      MG_ESC("queue"), MG_ESC(queue_name),
                      MG_ESC("vehicle_id"), MG_ESC(vehicle_id));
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
                  "{%m:%m,%m:%m,%m:%m,%m:%lld}",
                  MG_ESC("vehicle_id"), MG_ESC(v->vehicle_id),
                  MG_ESC("vehicle_type"), MG_ESC(v->vehicle_type),
                  MG_ESC("source_queue"), MG_ESC(source_queue),
                  MG_ESC("timestamp"), (long long) v->timestamp);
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
    } else if (s_static_dir && mg_match(hm->method, mg_str("GET"), NULL)) {
        struct mg_http_serve_opts opts = {.root_dir = s_static_dir};
        mg_http_serve_dir(c, hm, &opts);
    } else {
        mg_http_reply(c, 404, CORS_HEADERS, "{\"error\":\"not found\"}");
    }
}

/* Ctrl+C sets this so main() can leave its loop and free everything. */
static volatile sig_atomic_t s_stop = 0;
static void on_signal(int sig) { (void) sig; s_stop = 1; }

int main(void) {
    const char *port = getenv("PORT");
    char url[64];
    snprintf(url, sizeof(url), "http://0.0.0.0:%s", port && port[0] ? port : "8080");

    s_static_dir = getenv("STATIC_DIR");

    access_control_system_t sys;
    acs_init(&sys);
    signal(SIGINT, on_signal);
    signal(SIGTERM, on_signal);

    struct mg_mgr mgr;
    mg_mgr_init(&mgr);
    if (!mg_http_listen(&mgr, url, event_handler, &sys)) {
        fprintf(stderr, "Could not listen on %s\n", url);
        mg_mgr_free(&mgr);
        return 1;
    }

    printf("Gate console backend listening on %s\n", url);
    while (!s_stop) mg_mgr_poll(&mgr, 200);

    mg_mgr_free(&mgr);
    acs_free(&sys);
    return 0;
}
