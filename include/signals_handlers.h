#ifndef SIGNALS_HANDLERS_H
#define SIGNALS_HANDLERS_H

#include <signal.h>
#include <sys/types.h>
#include "ipc.h"

#define SIG_CLOSE_STATION SIGUSR1
#define SIG_BOOST_STATION SIGUSR2
#define SIG_RESTORE_STATION SIGRTMIN
#define SIG_FIRE_EVACUATION (SIGRTMIN + 1)

extern volatile sig_atomic_t sig1_close_flag;
extern volatile sig_atomic_t sig2_boost_flag;
extern volatile sig_atomic_t sig3_restore_flag;
extern volatile sig_atomic_t sig4_fire_flag;

int setup_signal_handlers(void);

int send_station_signal(const SharedState *state, int station_idx, int signo);

int broadcast_fire_signal(SharedState *state);

#endif