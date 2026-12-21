#include <errno.h>
#include <signal.h>
#include <stddef.h>
#include <stdio.h>
#include "signals_handlers.h"

volatile sig_atomic_t sig1_close_flag = 0;
volatile sig_atomic_t sig2_boost_flag = 0;
volatile sig_atomic_t sig3_restore_flag = 0;
volatile sig_atomic_t sig4_fire_flag = 0;

static void handle_signal(int signo, siginfo_t *info, void *context) {
    (void)info;
    (void)context;

    if (signo == SIG_CLOSE_STATION) {
        sig1_close_flag = 1;
    } else if (signo == SIG_BOOST_STATION) {
        sig2_boost_flag = 1;
    } else if (signo == SIG_RESTORE_STATION) {
        sig3_restore_flag = 1;
    } else if (signo == SIG_FIRE_EVACUATION) {
        sig4_fire_flag = 1;
    }
}

int setup_signal_handlers(void) {
    struct sigaction sa;
    sigemptyset(&sa.sa_mask);
    sa.sa_flags = SA_SIGINFO;
    sa.sa_sigaction = handle_signal;

    if (sigaction(SIG_CLOSE_STATION, &sa, NULL) == -1) {
        perror("sigaction SIG_CLOSE_STATION");
        return -1;
    }
    if (sigaction(SIG_BOOST_STATION, &sa, NULL) == -1) {
        perror("sigaction SIG_BOOST_STATION");
        return -1;
    }
    if (sigaction(SIG_RESTORE_STATION, &sa, NULL) == -1) {
        perror("sigaction SIG_RESTORE_STATION");
        return -1;
    }
    if (sigaction(SIG_FIRE_EVACUATION, &sa, NULL) == -1) {
        perror("sigaction SIG_FIRE_EVACUATION");
        return -1;
    }

    return 0;
}

int send_station_signal(const SharedState *state, int station_idx, int signo) {
    if (!state) {
        errno = EINVAL;
        return -1;
    }
    if (station_idx < 0 || station_idx >= NUM_STATIONS) {
        errno = EINVAL;
        return -1;
    }

    pid_t pid = state->tech_pids[station_idx];
    if (pid <= 0) {
        errno = ESRCH;
        return -1;
    }

    union sigval value;
    value.sival_int = station_idx;
    if (sigqueue(pid, signo, value) == -1) {
        perror("sigqueue station");
        return -1;
    }
    return 0;
}

int broadcast_fire_signal(SharedState *state) {
    if (!state) {
        errno = EINVAL;
        return -1;
    }

    union sigval value;
    value.sival_int = -1;
    int errors = 0;

    for (int i = 0; i < NUM_STATIONS; i++) {
        if (state->tech_pids[i] > 0 && sigqueue(state->tech_pids[i], SIG_FIRE_EVACUATION, value) == -1) {
            perror("sigqueue tech");
            errors++;
        }
    }
    for (int i = 0; i < NUM_DESKS; i++) {
        if (state->desk_pids[i] > 0 && sigqueue(state->desk_pids[i], SIG_FIRE_EVACUATION, value) == -1) {
            perror("sigqueue desk");
            errors++;
        }
    }
    if (state->cashier_pid > 0 && sigqueue(state->cashier_pid, SIG_FIRE_EVACUATION, value) == -1) {
        perror("sigqueue cashier");
        errors++;
    }

    return (errors == 0) ? 0 : -1;
}