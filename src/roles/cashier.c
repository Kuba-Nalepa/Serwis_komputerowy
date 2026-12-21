/* src/roles/cashier.c */
#include <stdbool.h>
#include <stdio.h>
#include <time.h>
#include "ipc.h"
#include "signals_handlers.h"

extern int sem_wait_simple(int semid, int sem_num);
extern int sem_post_simple(int semid, int sem_num);

static void log_cashier_event(SharedState *state, FILE *log_fp, const char *msg) {
    if (!state || !log_fp) return;

    while (sem_wait_simple(state->semid, SEM_MUTEX_LOG) == 1) {}

    time_t now = time(NULL);
    struct tm tm_info;
    if (localtime_r(&now, &tm_info) == NULL) {
        perror("localtime_r");
    }

    char time_str[16];
    strftime(time_str, sizeof(time_str), "%H:%M:%S", &tm_info);

    fprintf(log_fp, "[%s] [CASHIER] %s\n", time_str, msg);
    if (fflush(log_fp) != 0) {
        perror("fflush");
    }

    if (sem_post_simple(state->semid, SEM_MUTEX_LOG) < 0) {
        perror("sem_post_simple SEM_MUTEX_LOG");
    }
}

void cashier_run(SharedState *state, FILE *log_fp) {
    if (!state) return;

    int semid = state->semid;
    char msg[256];

    log_cashier_event(state, log_fp, "Cashier started.");

    while (true) {
        int wait_res = sem_wait_simple(semid, SEM_CASHIER);
        if (wait_res < 0) {
            perror("sem_wait_simple SEM_CASHIER");
            break;
        }

        while (sem_wait_simple(semid, SEM_MUTEX_STATE) == 1) {}
        if (sig4_fire_flag) {
            sig4_fire_flag = 0;
            state->fire_alert = true;
        }

        if (state->fire_alert) {
            sem_post_simple(semid, SEM_MUTEX_STATE);
            log_cashier_event(state, log_fp, "Signal 4 (fire): stopping checkout and evacuating.");
            break;
        }

        if (state->pay_queue_len == 0) {
            bool end = state->simulation_end;
            sem_post_simple(semid, SEM_MUTEX_STATE);
            if (end) {
                break;
            }
            continue;
        }

        int job_idx = state->pay_queue[0];
        for (int i = 1; i < state->pay_queue_len; i++) {
            state->pay_queue[i - 1] = state->pay_queue[i];
        }
        state->pay_queue_len--;

        if (job_idx < 0 || job_idx >= state->job_count) {
            sem_post_simple(semid, SEM_MUTEX_STATE);
            continue;
        }

        ClientJob *job = &state->jobs[job_idx];
        int client_id = job->client_id;
        double total_cost = job->estimated_cost;

        if (job->extra_accepted && job->extra_service_id >= 0 &&
            job->extra_service_id < state->service_count) {
            total_cost += state->services[job->extra_service_id].base_price;
        }

        job->estimated_cost = total_cost;
        job->state = JOB_PAID;
        int notify_sem = SEM_CLIENT_NOTIFY_BASE + (client_id % MAX_CLIENTS);
        sem_post_simple(semid, SEM_MUTEX_STATE);

        if (sem_post_simple(semid, notify_sem) < 0) {
            perror("sem_post_simple notify_sem");
        }

        snprintf(msg, sizeof(msg), "Processed payment for client #%d (total: %.2f).", client_id, total_cost);
        log_cashier_event(state, log_fp, msg);
    }

    log_cashier_event(state, log_fp, "Cashier loop exited.");
}