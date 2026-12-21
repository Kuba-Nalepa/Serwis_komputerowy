#include <errno.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <time.h>
#include "ipc.h"
#include "signals_handlers.h"

extern int sem_wait_simple(int semid, int sem_num);
extern int sem_post_simple(int semid, int sem_num);

static void log_client_event(SharedState *state, FILE *log_fp, int client_id, const char *msg) {
    if (!state || !log_fp) return;

    while (sem_wait_simple(state->semid, SEM_MUTEX_LOG) == 1) {}

    time_t now = time(NULL);
    struct tm tm_info;
    if (localtime_r(&now, &tm_info) == NULL) {
        perror("localtime_r");
    }

    char time_str[16];
    strftime(time_str, sizeof(time_str), "%H:%M:%S", &tm_info);

    fprintf(log_fp, "[%s] [CLIENT_%d] %s\n", time_str, client_id, msg);
    if (fflush(log_fp) != 0) {
        perror("fflush");
    }

    if (sem_post_simple(state->semid, SEM_MUTEX_LOG) < 0) {
        perror("sem_post_simple SEM_MUTEX_LOG");
    }
}

static char pick_random_brand(void) {
    const char brands[] = { 'A', 'E', 'I', 'O', 'U', 'Y', 'X' };
    size_t count = sizeof(brands) / sizeof(brands[0]);
    return brands[(size_t)rand() % count];
}

static bool is_fire_active(SharedState *state) {
    int semid = state->semid;
    while (sem_wait_simple(semid, SEM_MUTEX_STATE) == 1) {}
    if (sig4_fire_flag) {
        sig4_fire_flag = 0;
        state->fire_alert = true;
    }
    bool fire = state->fire_alert;
    if (sem_post_simple(semid, SEM_MUTEX_STATE) < 0) {
        perror("sem_post_simple SEM_MUTEX_STATE");
    }
    return fire;
}

static bool wait_notify_interruptible(SharedState *state, int notify_sem, int reply_sem) {
    int semid = state->semid;
    while (true) {
        int w = sem_wait_simple(semid, notify_sem);
        if (w == 0) {
            return true;
        }
        if (w < 0) {
            perror("sem_wait_simple notify_sem");
            return false;
        }
        if (is_fire_active(state)) {
            if (reply_sem >= 0 && sem_post_simple(semid, reply_sem) < 0) {
                perror("sem_post_simple reply_sem");
            }
            return false;
        }
    }
}

void client_run(SharedState *state, int client_id, int arrival_hour, int arrival_min, FILE *log_fp) {
    if (!state) return;

    int semid = state->semid;
    int client_slot = client_id % MAX_CLIENTS;
    int notify_sem = SEM_CLIENT_NOTIFY_BASE + client_slot;
    int reply_sem = SEM_CLIENT_REPLY_BASE + client_slot;
    char msg[256];

    srand((unsigned int)(time(NULL) ^ (unsigned int)(client_id * 2654435761U)));

    while (sem_wait_simple(semid, SEM_MUTEX_STATE) == 1) {}
    if (state->fire_alert || state->simulation_end) {
        sem_post_simple(semid, SEM_MUTEX_STATE);
        return;
    }

    if (state->job_count >= MAX_CLIENTS || state->service_count <= 0) {
        sem_post_simple(semid, SEM_MUTEX_STATE);
        log_client_event(state, log_fp, client_id, "No capacity or empty price list; leaving.");
        return;
    }

    int job_idx = state->job_count++;
    ClientJob *job = &state->jobs[job_idx];
    job->client_id = client_id;
    job->brand = pick_random_brand();
    job->service_id = rand() % state->service_count;
    job->extra_service_id = -1;
    job->arrival_time = time(NULL);

    int arrival_total_min = arrival_hour * 60 + arrival_min;
    int close_total_min = state->close_hour * 60;
    job->outside_hours = (arrival_total_min >= close_total_min - state->t1_minutes);

    ServiceItem *svc = &state->services[job->service_id];
    job->estimated_minutes = svc->base_minutes;
    job->estimated_cost = svc->base_price;
    job->quote_accepted = false;
    job->extra_accepted = false;
    job->extra_decision_ready = false;
    job->assigned_station = -1;
    job->state = JOB_NEW;

    /* Pick the shortest active service desk queue */
    int desk_idx = 0;
    if (state->desks[1].active && !state->desks[1].closing_draining &&
        (!state->desks[0].active || state->desks[1].queue_len < state->desks[0].queue_len)) {
        desk_idx = 1;
    }

    ServiceDesk *desk = &state->desks[desk_idx];
    if (desk->queue_len >= MAX_QUEUE_LEN) {
        job->state = JOB_REJECTED;
        sem_post_simple(semid, SEM_MUTEX_STATE);
        log_client_event(state, log_fp, client_id, "Desk queue full; leaving.");
        return;
    }

    desk->queue[desk->queue_len++] = job_idx;
    int desk_sem = (desk_idx == 0) ? SEM_DESK_0 : SEM_DESK_1;
    char brand = job->brand;
    sem_post_simple(semid, SEM_MUTEX_STATE);

    if (sem_post_simple(semid, desk_sem) < 0) {
        perror("sem_post_simple desk_sem");
    }

    snprintf(msg, sizeof(msg), "Arrived with brand %c and queued at desk %d.", brand, desk_idx + 1);
    log_client_event(state, log_fp, client_id, msg);

    /* Wait for desk quote or rejection on notify channel */
    if (!wait_notify_interruptible(state, notify_sem, -1)) {
        log_client_event(state, log_fp, client_id, "Evacuated due to signal 4 (fire) or IPC error.");
        return;
    }

    while (sem_wait_simple(semid, SEM_MUTEX_STATE) == 1) {}
    if (state->fire_alert) {
        sem_post_simple(semid, SEM_MUTEX_STATE);
        log_client_event(state, log_fp, client_id, "Evacuated due to signal 4 (fire).");
        return;
    }

    if (job->state == JOB_REJECTED) {
        sem_post_simple(semid, SEM_MUTEX_STATE);
        log_client_event(state, log_fp, client_id, "Rejected at desk; leaving.");
        return;
    }

    /* 95% quote acceptance rate */
    job->quote_accepted = ((rand() % 100) < 95);
    bool accepted = job->quote_accepted;
    sem_post_simple(semid, SEM_MUTEX_STATE);

    if (sem_post_simple(semid, reply_sem) < 0) {
        perror("sem_post_simple reply_sem");
    }
    if (sem_post_simple(semid, desk_sem) < 0) {
        perror("sem_post_simple desk_sem");
    }

    if (!accepted) {
        log_client_event(state, log_fp, client_id, "Declined quote and left.");
        return;
    }

    /* Wait for extra fault decision or payment completion */
    while (true) {
        if (!wait_notify_interruptible(state, notify_sem, reply_sem)) {
            while (sem_wait_simple(semid, SEM_MUTEX_STATE) == 1) {}
            job->state = JOB_CANCELLED_FIRE;
            sem_post_simple(semid, SEM_MUTEX_STATE);
            log_client_event(state, log_fp, client_id, "Left without device due to signal 4 (fire).");
            return;
        }

        while (sem_wait_simple(semid, SEM_MUTEX_STATE) == 1) {}
        if (state->fire_alert || sig4_fire_flag) {
            sig4_fire_flag = 0;
            state->fire_alert = true;
            job->state = JOB_CANCELLED_FIRE;
            sem_post_simple(semid, SEM_MUTEX_STATE);
            if (sem_post_simple(semid, reply_sem) < 0) {
                perror("sem_post_simple reply_sem");
            }
            log_client_event(state, log_fp, client_id, "Left without device due to signal 4 (fire).");
            return;
        }

        JobState st = job->state;
        if (st == JOB_EXTRA_FAULT_PENDING) {
            /* 75% extra fault acceptance rate */
            job->extra_accepted = ((rand() % 100) < 75);
            job->extra_decision_ready = true;
            bool extra_ok = job->extra_accepted;
            sem_post_simple(semid, SEM_MUTEX_STATE);

            if (sem_post_simple(semid, reply_sem) < 0) {
                perror("sem_post_simple reply_sem");
            }
            snprintf(msg, sizeof(msg), "Extra fault %s.", extra_ok ? "accepted" : "declined");
            log_client_event(state, log_fp, client_id, msg);
            continue;
        }

        if (st == JOB_PAID) {
            job->state = JOB_DONE;
            double paid = job->estimated_cost;
            sem_post_simple(semid, SEM_MUTEX_STATE);

            snprintf(msg, sizeof(msg), "Paid %.2f and picked up repaired device.", paid);
            log_client_event(state, log_fp, client_id, msg);
            return;
        }

        sem_post_simple(semid, SEM_MUTEX_STATE);
    }
}