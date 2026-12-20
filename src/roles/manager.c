#include <stdbool.h>
#include <stdio.h>
#include <time.h>
#include "ipc.h"
#include "signals_handlers.h"

extern int sem_wait_simple(int semid, int sem_num);
extern int sem_post_simple(int semid, int sem_num);

static void log_manager_event(SharedState *state, FILE *log_fp, const char *msg) {
    if (!state || !log_fp) return;

    while (sem_wait_simple(state->semid, SEM_MUTEX_LOG) == 1) {}

    time_t now = time(NULL);
    struct tm tm_info;
    if (localtime_r(&now, &tm_info) == NULL) {
        perror("localtime_r");
    }

    char time_str[16];
    strftime(time_str, sizeof(time_str), "%H:%M:%S", &tm_info);

    fprintf(log_fp, "[%s] [MANAGER] %s\n", time_str, msg);
    if (fflush(log_fp) != 0) {
        perror("fflush");
    }

    sem_post_simple(state->semid, SEM_MUTEX_LOG);
}

static void sleep_ms(long ms) {
    struct timespec ts = {
        .tv_sec = ms / 1000,
        .tv_nsec = (ms % 1000) * 1000000L
    };
    while (nanosleep(&ts, &ts) == -1) {
        /* Retry on EINTR */
    }
}

void manager_run(SharedState *state, int duration_sec, bool trigger_fire, FILE *log_fp) {
    if (!state) return;

    char msg[256];
    log_manager_event(state, log_fp, "Manager control loop started.");

    if (duration_sec > 2) {
        sleep_ms(1000);
        if (send_station_signal(state, 1, SIG_BOOST_STATION) == -1) {
            perror("sigqueue SIG_BOOST_STATION");
        } else {
            log_manager_event(state, log_fp, "Sent signal 2 (boost) to station 2.");
        }

        sleep_ms(1000);
        if (send_station_signal(state, 1, SIG_RESTORE_STATION) == -1) {
            perror("sigqueue SIG_RESTORE_STATION");
        } else {
            log_manager_event(state, log_fp, "Sent signal 3 (restore) to station 2.");
        }

        long remaining_ms = (long)(duration_sec - 2) * 1000L;
        if (remaining_ms > 0) {
            sleep_ms(remaining_ms);
        }
    }

    if (trigger_fire) {
        while (sem_wait_simple(state->semid, SEM_MUTEX_STATE) == 1) {}
        state->fire_alert = true;
        sem_post_simple(state->semid, SEM_MUTEX_STATE);

        if (broadcast_fire_signal(state) == -1) {
            perror("broadcast_fire_signal");
        }
        log_manager_event(state, log_fp, "Sent signal 4 (fire evacuation) to all workers.");
    } else {
        while (sem_wait_simple(state->semid, SEM_MUTEX_STATE) == 1) {}
        state->simulation_end = true;
        sem_post_simple(state->semid, SEM_MUTEX_STATE);

        /* Wake waiting workers so they can exit cleanly */
        sem_post_simple(state->semid, SEM_CASHIER);
        sem_post_simple(state->semid, SEM_DESK_0);
        sem_post_simple(state->semid, SEM_DESK_1);
        for (int i = 0; i < NUM_STATIONS; i++) {
            sem_post_simple(state->semid, SEM_STATION_0 + i);
        }
        log_manager_event(state, log_fp, "Simulation end flag set; workers woken.");
    }

    snprintf(msg, sizeof(msg), "Manager loop finished (fire=%s).", trigger_fire ? "yes" : "no");
    log_manager_event(state, log_fp, msg);
}