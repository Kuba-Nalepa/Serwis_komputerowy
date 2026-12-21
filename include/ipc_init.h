#ifndef IPC_INIT_H
#define IPC_INIT_H

#include "ipc.h"

int sem_wait_simple(int semid, int sem_num);
int sem_post_simple(int semid, int sem_num);
SharedState *ipc_init(const char *path, char proj_id, int *out_shmid, int *out_semid);
void ipc_cleanup(SharedState *state, int shmid, int semid);

#endif