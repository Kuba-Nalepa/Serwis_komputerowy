#include <errno.h>
#include <stdio.h>
#include <string.h>
#include <sys/ipc.h>
#include <sys/sem.h>
#include <sys/shm.h>
#include "ipc.h"

static int init_sem_value(int semid, int sem_num, int value) {
    if (semctl(semid, sem_num, SETVAL, value) == -1) {
        perror("semctl SETVAL");
        return -1;
    }
    return 0;
}

int sem_wait_simple(int semid, int sem_num) {
    struct sembuf op = { (unsigned short)sem_num, -1, 0 };
    while (semop(semid, &op, 1) == -1) {
        if (errno == EINTR) {
            return 1;
        }
        perror("semop wait");
        return -1;
    }
    return 0;
}

int sem_post_simple(int semid, int sem_num) {
    struct sembuf op = { (unsigned short)sem_num, 1, 0 };
    while (semop(semid, &op, 1) == -1) {
        if (errno == EINTR) {
            continue;
        }
        perror("semop post");
        return -1;
    }
    return 0;
}

SharedState *ipc_init(const char *path, char proj_id, int *out_shmid, int *out_semid) {
    if (!path) {
        errno = EINVAL;
        perror("ipc_init path");
        return NULL;
    }

    key_t key = ftok(path, (int)proj_id);
    if (key == -1) {
        perror("ftok");
        return NULL;
    }

    int shmid = shmget(key, sizeof(SharedState), IPC_CREAT | 0600);
    if (shmid == -1) {
        perror("shmget");
        return NULL;
    }

    SharedState *state = (SharedState *)shmat(shmid, NULL, 0);
    if (state == (void *)-1) {
        perror("shmat");
        if (shmctl(shmid, IPC_RMID, NULL) == -1) {
            perror("shmctl IPC_RMID");
        }
        return NULL;
    }

    memset(state, 0, sizeof(*state));

    int semid = semget(key, SEM_TOTAL_COUNT, IPC_CREAT | 0600);
    if (semid == -1) {
        perror("semget");
        if (shmdt(state) == -1) {
            perror("shmdt");
        }
        if (shmctl(shmid, IPC_RMID, NULL) == -1) {
            perror("shmctl IPC_RMID");
        }
        return NULL;
    }

    if (init_sem_value(semid, SEM_MUTEX_STATE, 1) == -1 ||
        init_sem_value(semid, SEM_MUTEX_LOG, 1) == -1) {
        ipc_cleanup(state, shmid, semid);
        return NULL;
    }

    for (int i = SEM_CASHIER; i < SEM_TOTAL_COUNT; i++) {
        if (init_sem_value(semid, i, 0) == -1) {
            ipc_cleanup(state, shmid, semid);
            return NULL;
        }
    }

    state->shmid = shmid;
    state->semid = semid;
    if (out_shmid) {
        *out_shmid = shmid;
    }
    if (out_semid) {
        *out_semid = semid;
    }
    return state;
}

void ipc_cleanup(SharedState *state, int shmid, int semid) {
    if (state && state != (void *)-1) {
        if (shmdt(state) == -1) {
            perror("shmdt");
        }
    }
    if (shmid >= 0) {
        if (shmctl(shmid, IPC_RMID, NULL) == -1) {
            perror("shmctl IPC_RMID");
        }
    }
    if (semid >= 0) {
        if (semctl(semid, 0, IPC_RMID) == -1) {
            perror("semctl IPC_RMID");
        }
    }
}