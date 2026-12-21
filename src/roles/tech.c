#include <errno.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "ipc.h"
#include "signals_handlers.h"

extern int sem_wait_simple(int semid, int sem_num);
extern int sem_post_simple(int semid, int sem_num);

static void log_tech_event(SharedState *state, FILE *log_fp, int station_idx, const char *msg) {
    if (!state || !log_fp) return;

    while (sem_wait_simple(state->semid, SEM_MUTEX_LOG) == 1) {}

    time_t now = time(NULL);
    struct tm tm_info;
    if (localtime_r(&now, &tm_info) == NULL) {
        perror("localtime_r");
    }

    char time_str[16];
    strftime(time_str, sizeof(time_str), "%H:%M:%S", &tm_info);

    fprintf(log_fp, "[%s] [TECH_%d] %s\n", time_str, station_idx + 1, msg);
    if (fflush(log_fp) != 0) {
        perror("fflush");
    }

    if (sem_post_simple(state->semid, SEM_MUTEX_LOG) < 0) {
        perror("sem_post_simple SEM_MUTEX_LOG");
    }
}

static int calc_repair_time(int base_minutes, SpeedMode mode) {
    if (base_minutes < 1) base_minutes = 1;
    if (mode == SPEED_BOOSTED) {
        int boosted = base_minutes / 2;
        return (boosted < 1) ? 1 : boosted;
    }
    return base_minutes;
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

static bool sleep_interruptible_ms(SharedState *state, int total_ms) {
    int elapsed_ms = 0;
    while (elapsed_ms < total_ms) {
        if (is_fire_active(state)) {
            return false;
        }
        int step_ms = (total_ms - elapsed_ms < 20) ? (total_ms - elapsed_ms) : 20;
        struct timespec ts = {
            .tv_sec = step_ms / 1000,
            .tv_nsec = (long)(step_ms % 1000) * 1000000L
        };
        while (nanosleep(&ts, &ts) == -1) {
            if (errno != EINTR) {
                perror("nanosleep");
                return false;
            }
            if (is_fire_active(state)) {
                return false;
            }
        }
        elapsed_ms += step_ms;
    }
    return true;
}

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
            int w = sem_wait_simple(semid, station_sem);
            if (w < 0) {
                perror("sem_wait_simple station");
                break;
            }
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
        job->extra_decision_ready = false;
        job->extra_accepted = false;

        int client_id = job->client_id;
        int base_min = job->estimated_minutes;
        SpeedMode mode = st->speed_mode;
        sem_post_simple(semid, SEM_MUTEX_STATE);

        snprintf(msg, sizeof(msg), "Starting repair for client #%d (%d base min).", client_id, base_min);
        log_tech_event(state, log_fp, station_idx, msg);

        if (!sleep_interruptible_ms(state, calc_repair_time(base_min, mode) * 50)) {
            log_tech_event(state, log_fp, station_idx, "Repair interrupted by signal 4 (fire).");
            break;
        }

        bool aborted = false;

        if ((rand() % 100) < 20) {
            int client_slot = client_id % MAX_CLIENTS;
            int notify_sem = SEM_CLIENT_NOTIFY_BASE + client_slot;
            int reply_sem = SEM_CLIENT_REPLY_BASE + client_slot;

            while (sem_wait_simple(semid, SEM_MUTEX_STATE) == 1) {}
            if (!state->fire_alert && state->service_count > 0) {
                job->extra_service_id = (job->service_id + 1) % state->service_count;
                job->extra_decision_ready = false;
                job->extra_accepted = false;
                job->state = JOB_EXTRA_FAULT_PENDING;
                int extra_min = state->services[job->extra_service_id].base_minutes;
                sem_post_simple(semid, SEM_MUTEX_STATE);

                if (sem_post_simple(semid, notify_sem) < 0) {
                    perror("sem_post_simple notify_sem");
                }

                snprintf(msg, sizeof(msg), "Found extra fault for client #%d; waiting for reply.", client_id);
                log_tech_event(state, log_fp, station_idx, msg);

                while (true) {
                    int r = sem_wait_simple(semid, reply_sem);
                    if (r < 0) {
                        perror("sem_wait_simple reply_sem");
                        aborted = true;
                        break;
                    }

                    while (sem_wait_simple(semid, SEM_MUTEX_STATE) == 1) {}
                    if (sig4_fire_flag) {
                        sig4_fire_flag = 0;
                        state->fire_alert = true;
                    }
                    bool fire = state->fire_alert;
                    bool ready = job->extra_decision_ready;
                    bool accepted = job->extra_accepted;
                    SpeedMode cur_mode = st->speed_mode;
                    sem_post_simple(semid, SEM_MUTEX_STATE);

                    if (fire) {
                        aborted = true;
                        break;
                    }
                    if (ready) {
                        if (accepted) {
                            if (!sleep_interruptible_ms(state, calc_repair_time(extra_min, cur_mode) * 50)) {
                                aborted = true;
                                break;
                            }
                            log_tech_event(state, log_fp, station_idx, "Extra repair completed.");
                        } else {
                            log_tech_event(state, log_fp, station_idx, "Client declined extra repair.");
                        }
                        break;
                    }
                }
            } else {
                sem_post_simple(semid, SEM_MUTEX_STATE);
            }
        }

        if (aborted) {
            log_tech_event(state, log_fp, station_idx, "Technician aborted due to signal 4 (fire) or IPC error.");
            break;
        }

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
        int client_slot = client_id % MAX_CLIENTS;
        int notify_sem = SEM_CLIENT_NOTIFY_BASE + client_slot;
        sem_post_simple(semid, SEM_MUTEX_STATE);

        if (sem_post_simple(semid, SEM_CASHIER) < 0) {
            perror("sem_post_simple SEM_CASHIER");
        }
        if (sem_post_simple(semid, notify_sem) < 0) {
            perror("sem_post_simple notify_sem");
        }

        snprintf(msg, sizeof(msg), "Finished repair for client #%d and sent form to payment queue.", client_id);
        log_tech_event(state, log_fp, station_idx, msg);

        if (close_now) {
            log_tech_event(state, log_fp, station_idx, "Station closed after finishing active repair (signal 1).");
        }
    }

    log_tech_event(state, log_fp, station_idx, "Technician loop exited.");
}