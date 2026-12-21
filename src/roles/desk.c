#include <stdbool.h>
#include <stdio.h>
#include <time.h>
#include "ipc.h"
#include "signals_handlers.h"

extern int sem_wait_simple(int semid, int sem_num);
extern int sem_post_simple(int semid, int sem_num);

static void log_desk_event(SharedState *state, FILE *log_fp, int desk_idx, const char *msg) {
    if (!state || !log_fp) return;

    while (sem_wait_simple(state->semid, SEM_MUTEX_LOG) == 1) {}

    time_t now = time(NULL);
    struct tm tm_info;
    if (localtime_r(&now, &tm_info) == NULL) {
        perror("localtime_r");
    }

    char time_str[16];
    strftime(time_str, sizeof(time_str), "%H:%M:%S", &tm_info);

    fprintf(log_fp, "[%s] [DESK_%d] %s\n", time_str, desk_idx + 1, msg);
    if (fflush(log_fp) != 0) {
        perror("fflush");
    }

    if (sem_post_simple(state->semid, SEM_MUTEX_LOG) < 0) {
        perror("sem_post_simple SEM_MUTEX_LOG");
    }
}

static int station_for_brand(char brand) {
    if (brand == 'A' || brand == 'E') return 0;    /* Station 1 */
    if (brand == 'I') return 1;                 /* Station 2 */
    if (brand == 'O') return 2;                 /* Station 3 */
    if (brand == 'U' || brand == 'Y') return 3; /* Station 4 */
    return -1;
}

static bool is_brand_u_present(const SharedState *state) {
    const RepairStation *s4 = &state->stations[3];
    if (s4->busy && s4->current_job_idx >= 0 && s4->current_job_idx < state->job_count) {
        if (state->jobs[s4->current_job_idx].brand == 'U') {
            return true;
        }
    }
    for (int i = 0; i < s4->queue_len; i++) {
        int j_idx = s4->queue[i];
        if (j_idx >= 0 && j_idx < state->job_count && state->jobs[j_idx].brand == 'U') {
            return true;
        }
    }
    return false;
}

void desk_run(SharedState *state, int desk_idx, FILE *log_fp) {
    if (!state || desk_idx < 0 || desk_idx >= NUM_DESKS) return;

    int semid = state->semid;
    int desk_sem = (desk_idx == 0) ? SEM_DESK_0 : SEM_DESK_1;
    char msg[256];

    while (true) {
        int w = sem_wait_simple(semid, desk_sem);
        if (w < 0) {
            perror("sem_wait_simple desk_sem");
            break;
        }

        while (sem_wait_simple(semid, SEM_MUTEX_STATE) == 1) {}
        if (sig4_fire_flag) {
            sig4_fire_flag = 0;
            state->fire_alert = true;
        }
        if (state->fire_alert || state->simulation_end) {
            sem_post_simple(semid, SEM_MUTEX_STATE);
            break;
        }

        ServiceDesk *desk = &state->desks[desk_idx];
        if (desk->queue_len == 0) {
            if (desk_idx == 1 && desk->closing_draining) {
                desk->active = false;
                desk->closing_draining = false;
                sem_post_simple(semid, SEM_MUTEX_STATE);
                log_desk_event(state, log_fp, desk_idx, "Desk 2 finished its queue and closed.");
            } else {
                sem_post_simple(semid, SEM_MUTEX_STATE);
            }
            continue;
        }

        int job_idx = desk->queue[0];
        for (int i = 1; i < desk->queue_len; i++) {
            desk->queue[i - 1] = desk->queue[i];
        }
        desk->queue_len--;

        ClientJob *job = &state->jobs[job_idx];
        int client_id = job->client_id;
        char brand = job->brand;
        int est_min = job->estimated_minutes;
        int st_idx = station_for_brand(brand);

        int client_slot = client_id % MAX_CLIENTS;
        int notify_sem = SEM_CLIENT_NOTIFY_BASE + client_slot;
        int reply_sem = SEM_CLIENT_REPLY_BASE + client_slot;

        if (st_idx < 0 || (brand == 'Y' && is_brand_u_present(state))) {
            job->state = JOB_REJECTED;
            sem_post_simple(semid, SEM_MUTEX_STATE);

            snprintf(msg, sizeof(msg), "Rejected client #%d (brand %c): unsupported brand or brand U active.", client_id, brand);
            log_desk_event(state, log_fp, desk_idx, msg);
            if (sem_post_simple(semid, notify_sem) < 0) {
                perror("sem_post_simple notify_sem");
            }
            continue;
        }

        RepairStation *target_st = &state->stations[st_idx];
        if (!target_st->open || state->remaining_work_min < est_min || target_st->queue_len >= MAX_QUEUE_LEN) {
            job->state = JOB_REJECTED;
            sem_post_simple(semid, SEM_MUTEX_STATE);

            snprintf(msg, sizeof(msg), "Rejected client #%d (brand %c): station closed or work hours limit exceeded.", client_id, brand);
            log_desk_event(state, log_fp, desk_idx, msg);
            if (sem_post_simple(semid, notify_sem) < 0) {
                perror("sem_post_simple notify_sem");
            }
            continue;
        }

        job->state = JOB_QUOTED;
        sem_post_simple(semid, SEM_MUTEX_STATE);
        if (sem_post_simple(semid, notify_sem) < 0) {
            perror("sem_post_simple notify_sem");
        }

        bool aborted = false;
        while (true) {
            int r = sem_wait_simple(semid, reply_sem);
            if (r < 0) {
                perror("sem_wait_simple reply_sem");
                aborted = true;
                break;
            }
            if (r == 0) {
                break;
            }

            while (sem_wait_simple(semid, SEM_MUTEX_STATE) == 1) {}
            bool f = state->fire_alert || sig4_fire_flag;
            if (sig4_fire_flag) {
                sig4_fire_flag = 0;
                state->fire_alert = true;
                f = true;
            }
            sem_post_simple(semid, SEM_MUTEX_STATE);
            if (f) {
                aborted = true;
                break;
            }
        }

        if (aborted) {
            log_desk_event(state, log_fp, desk_idx, "Desk interrupted by signal 4 (fire) or IPC error.");
            break;
        }

        while (sem_wait_simple(semid, SEM_MUTEX_STATE) == 1) {}
        if (state->fire_alert) {
            sem_post_simple(semid, SEM_MUTEX_STATE);
            break;
        }

        if (!job->quote_accepted) {
            job->state = JOB_REJECTED;
            sem_post_simple(semid, SEM_MUTEX_STATE);

            snprintf(msg, sizeof(msg), "Client #%d declined quote and left.", client_id);
            log_desk_event(state, log_fp, desk_idx, msg);
            continue;
        }

        state->remaining_work_min -= est_min;
        job->assigned_station = st_idx;
        job->state = JOB_QUEUED_REPAIR;
        target_st->queue[target_st->queue_len++] = job_idx;

        if (desk_idx == 1 && desk->closing_draining && desk->queue_len == 0) {
            desk->active = false;
            desk->closing_draining = false;
        }
        sem_post_simple(semid, SEM_MUTEX_STATE);

        if (sem_post_simple(semid, SEM_STATION_0 + st_idx) < 0) {
            perror("sem_post_simple station_sem");
        }

        snprintf(msg, sizeof(msg), "Accepted client #%d (brand %c) for station %d (%d min reserved).", client_id, brand, st_idx + 1, est_min);
        log_desk_event(state, log_fp, desk_idx, msg);
    }

    log_desk_event(state, log_fp, desk_idx, "Service desk loop exited.");
}