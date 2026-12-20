/* src/tech.c */
#include <errno.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "ipc.h"
#include "signals_handlers.h"

/* Declared in src/ipc_init.c */
extern int sem_wait_simple(int semid, int sem_num);
extern int sem_post_simple(int semid, int sem_num);

/* Simple thread-safe log helper using SEM_MUTEX_LOG */
static void log_tech_event(SharedState *state, FILE *log_fp, int station_idx, const char *msg) {
    if (!state || !log_fp) return;

    while (sem_wait_simple(state->semid, SEM_MUTEX_LOG) == 1) {}

    time_t now = time(NULL);
    struct tm tm_info;
    localtime_r(&now, &tm_info);
    char time_str[16];
    strftime(time_str, sizeof(time_str), "%H:%M:%S", &tm_info);

    fprintf(log_fp, "[%s] [TECH_%d] %s\n", time_str, station_idx + 1, msg);
    fflush(log_fp);

    sem_post_simple(state->semid, SEM_MUTEX_LOG);
}

/* Compute repair duration with 50% speed boost when enabled */
static int calc_repair_time(int base_minutes, SpeedMode mode) {
    if (base_minutes < 1) base_minutes = 1;
    if (mode == SPEED_BOOSTED) {
        int boosted = base_minutes / 2;
        return (boosted < 1) ? 1 : boosted;
    }
    return base_minutes;
}

/* Handle signals 1-4 for a given repair station */
static void process_signals(SharedState *state, int station_idx, FILE *log_fp) {
    int semid = state->semid;
    char buf[256];

    while (sem_wait_simple(semid, SEM_MUTEX_STATE) == 1) {}
    RepairStation *st = &state->stations[station_idx];

    if (sig4_fire_flag) {
        sig4_fire_flag = 0;
        state->fire_alert = true;
        st->busy = false;
        st->open = false;
        sem_post_simple(semid, SEM_MUTEX_STATE);
        log_tech_event(state, log_fp, station_idx, "Signal 4 (fire): stopping work and evacuating.");
        return;
    }

    if (sig1_close_flag) {
        sig1_close_flag = 0;
        if (!state->fire_alert) {
            if (st->busy) {
                st->close_after_job = true;
                sem_post_simple(semid, SEM_MUTEX_STATE);
                log_tech_event(state, log_fp, station_idx, "Signal 1: will close after finishing current job.");
                while (sem_wait_simple(semid, SEM_MUTEX_STATE) == 1) {}
            } else {
                st->open = false;
                st->close_after_job = false;
                for (int i = 0; i < st->queue_len; i++) {
                    int job_idx = st->queue[i];
                    if (job_idx >= 0 && job_idx < state->job_count) {
                        state->jobs[job_idx].assigned_station = -1;
                    }
                }
                st->queue_len = 0;
                sem_post_simple(semid, SEM_MUTEX_STATE);
                log_tech_event(state, log_fp, station_idx, "Signal 1: station closed immediately.");
                return;
            }
        }
    }

    if (sig2_boost_flag) {
        sig2_boost_flag = 0;
        if (!state->fire_alert && st->open && st->speed_mode == SPEED_NORMAL) {
            st->speed_mode = SPEED_BOOSTED;
            sem_post_simple(semid, SEM_MUTEX_STATE);
            snprintf(buf, sizeof(buf), "Signal 2: repair time boosted by 50%%.");
            log_tech_event(state, log_fp, station_idx, buf);
            while (sem_wait_simple(semid, SEM_MUTEX_STATE) == 1) {}
        } else {
            sem_post_simple(semid, SEM_MUTEX_STATE);
            log_tech_event(state, log_fp, station_idx, "Signal 2: ignored (already boosted or closed).");
            while (sem_wait_simple(semid, SEM_MUTEX_STATE) == 1) {}
        }
    }

    if (sig3_restore_flag) {
        sig3_restore_flag = 0;
        if (!state->fire_alert && st->speed_mode == SPEED_BOOSTED) {
            st->speed_mode = SPEED_NORMAL;
            sem_post_simple(semid, SEM_MUTEX_STATE);
            log_tech_event(state, log_fp, station_idx, "Signal 3: restored normal repair time.");
            while (sem_wait_simple(semid, SEM_MUTEX_STATE) == 1) {}
        } else {
            sem_post_simple(semid, SEM_MUTEX_STATE);
            log_tech_event(state, log_fp, station_idx, "Signal 3: ignored (no active boost from signal 2).");
            while (sem_wait_simple(semid, SEM_MUTEX_STATE) == 1) {}
        }
    }

    sem_post_simple(semid, SEM_MUTEX_STATE);
}

/* Main loop for an IT technician at repair station 0..3 */
void tech_run(SharedState *state, int station_idx, FILE *log_fp) {
    if (!state || station_idx < 0 || station_idx >= NUM_STATIONS) return;

    int semid = state->semid;
    int station_sem = SEM_STATION_0 + station_idx;
    char msg[256];

    while (true) {
        process_signals(state, station_idx, log_fp);

        while (sem_wait_simple(semid, SEM_MUTEX_STATE) == 1) {}
        if (state->fire_alert || state->simulation_end) {
            sem_post_simple(semid, SEM_MUTEX_STATE);
            break;
        }

        RepairStation *st = &state->stations[station_idx];
        if (st->queue_len == 0) {
            sem_post_simple(semid, SEM_MUTEX_STATE);
            if (sem_wait_simple(semid, station_sem) < 0) break;
            continue;
        }

        int job_idx = st->queue[0];
        for (int i = 1; i < st->queue_len; i++) {
            st->queue[i - 1] = st->queue[i];
        }
        st->queue_len--;

        st->busy = true;
        st->current_job_idx = job_idx;
        ClientJob *job = &state->jobs[job_idx];
        job->state = JOB_IN_REPAIR;
        job->assigned_station = station_idx;

        int client_id = job->client_id;
        int base_min = job->estimated_minutes;
        SpeedMode mode = st->speed_mode;
        sem_post_simple(semid, SEM_MUTEX_STATE);

        snprintf(msg, sizeof(msg), "Starting repair for client #%d (%d base min).", client_id, base_min);
        log_tech_event(state, log_fp, station_idx, msg);

        /* Simulated repair delay in short chunks to stay responsive to fire signal */
        int total_ms = calc_repair_time(base_min, mode) * 50;
        int elapsed_ms = 0;
        bool aborted = false;

        while (elapsed_ms < total_ms) {
            while (sem_wait_simple(semid, SEM_MUTEX_STATE) == 1) {}
            bool fire = state->fire_alert || sig4_fire_flag;
            if (sig4_fire_flag) {
                sig4_fire_flag = 0;
                state->fire_alert = true;
                fire = true;
            }
            sem_post_simple(semid, SEM_MUTEX_STATE);

            if (fire) {
                aborted = true;
                break;
            }

            struct timespec ts = { .tv_sec = 0, .tv_nsec = 20000000L };
            nanosleep(&ts, NULL);
            elapsed_ms += 20;
        }

        if (aborted) {
            log_tech_event(state, log_fp, station_idx, "Repair interrupted by signal 4 (fire).");
            break;
        }

        /* Around 20% chance of discovering an extra fault during diagnostics */
        if ((rand() % 100) < 20) {
            while (sem_wait_simple(semid, SEM_MUTEX_STATE) == 1) {}
            if (!state->fire_alert && state->service_count > 0) {
                job->extra_service_id = (job->service_id + 1) % state->service_count;
                job->state = JOB_EXTRA_FAULT_PENDING;
                int extra_min = state->services[job->extra_service_id].base_minutes;
                sem_post_simple(semid, SEM_MUTEX_STATE);

                snprintf(msg, sizeof(msg), "Found extra fault for client #%d; waiting for client decision.", client_id);
                log_tech_event(state, log_fp, station_idx, msg);

                int client_sem = SEM_CLIENT_BASE + (client_id % MAX_CLIENTS);
                while (sem_wait_simple(semid, client_sem) == 1) {
                    while (sem_wait_simple(semid, SEM_MUTEX_STATE) == 1) {}
                    bool f = state->fire_alert;
                    sem_post_simple(semid, SEM_MUTEX_STATE);
                    if (f) {
                        aborted = true;
                        break;
                    }
                }

                if (!aborted) {
                    while (sem_wait_simple(semid, SEM_MUTEX_STATE) == 1) {}
                    bool accepted = job->extra_accepted;
                    SpeedMode cur_mode = st->speed_mode;
                    sem_post_simple(semid, SEM_MUTEX_STATE);

                    if (accepted) {
                        int extra_ms = calc_repair_time(extra_min, cur_mode) * 50;
                        struct timespec ts = { .tv_sec = extra_ms / 1000, .tv_nsec = (extra_ms % 1000) * 1000000L };
                        nanosleep(&ts, NULL);
                        log_tech_event(state, log_fp, station_idx, "Extra repair completed.");
                    }
                }
            } else {
                sem_post_simple(semid, SEM_MUTEX_STATE);
            }
        }

        if (aborted) break;

        /* Hand off completed repair form to cashier/service desk */
        while (sem_wait_simple(semid, SEM_MUTEX_STATE) == 1) {}
        job->state = JOB_READY_TO_PAY;
        if (state->pay_queue_len < MAX_CLIENTS) {
            state->pay_queue[state->pay_queue_len++] = job_idx;
        }
        st->busy = false;
        st->current_job_idx = -1;

        bool close_now = st->close_after_job;
        if (close_now) {
            st->open = false;
            st->close_after_job = false;
        }
        sem_post_simple(semid, SEM_MUTEX_STATE);

        sem_post_simple(semid, SEM_CASHIER);

        snprintf(msg, sizeof(msg), "Finished repair for client #%d and sent form to payment queue.", client_id);
        log_tech_event(state, log_fp, station_idx, msg);

        if (close_now) {
            log_tech_event(state, log_fp, station_idx, "Station closed after finishing active repair (signal 1).");
        }
    }

    log_tech_event(state, log_fp, station_idx, "Technician loop exited.");
}