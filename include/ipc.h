#ifndef IPC_H
#define IPC_H

#include <stdbool.h>
#include <sys/types.h>
#include <time.h>

#define NUM_STATIONS 4
#define NUM_DESKS 2
#define MAX_SERVICES 32
#define MAX_CLIENTS 256
#define MAX_QUEUE_LEN 128

enum {
    SEM_MUTEX_STATE = 0,
    SEM_MUTEX_LOG = 1,
    SEM_CASHIER = 2,
    SEM_DESK_0 = 3,
    SEM_DESK_1 = 4,
    SEM_STATION_0 = 5,
    SEM_STATION_1 = 6,
    SEM_STATION_2 = 7,
    SEM_STATION_3 = 8,
    SEM_CLIENT_NOTIFY_BASE = 9,
    SEM_CLIENT_REPLY_BASE = SEM_CLIENT_NOTIFY_BASE + MAX_CLIENTS,
    SEM_TOTAL_COUNT = SEM_CLIENT_REPLY_BASE + MAX_CLIENTS
};

typedef enum {
    SPEED_NORMAL = 0,
    SPEED_BOOSTED = 1
} SpeedMode;

typedef enum {
    JOB_NEW = 0,
    JOB_QUOTED,
    JOB_REJECTED,
    JOB_QUEUED_REPAIR,
    JOB_IN_REPAIR,
    JOB_EXTRA_FAULT_PENDING,
    JOB_READY_TO_PAY,
    JOB_PAID,
    JOB_DONE,
    JOB_CANCELLED_FIRE
} JobState;

typedef struct {
    int id;
    char name[64];
    int base_minutes;
    double base_price;
    bool is_critical;
} ServiceItem;

typedef struct {
    int client_id;
    char brand;
    int service_id;
    int extra_service_id;
    time_t arrival_time;
    bool outside_hours;
    int estimated_minutes;
    double estimated_cost;
    bool quote_accepted;
    bool extra_accepted;
    bool extra_decision_ready;
    int assigned_station;
    JobState state;
} ClientJob;

typedef struct {
    int id;
    bool open;
    bool close_after_job;
    bool busy;
    int current_job_idx;
    SpeedMode speed_mode;
    int queue[MAX_QUEUE_LEN];
    int queue_len;
} RepairStation;

typedef struct {
    int id;
    bool active;
    bool closing_draining;
    int queue[MAX_QUEUE_LEN];
    int queue_len;
} ServiceDesk;

typedef struct {
    int shmid;
    int semid;

    int open_hour;
    int close_hour;
    int t1_minutes;
    int k1_threshold;
    int remaining_work_min;

    bool fire_alert;
    bool simulation_end;

    int service_count;
    ServiceItem services[MAX_SERVICES];

    int job_count;
    ClientJob jobs[MAX_CLIENTS];

    RepairStation stations[NUM_STATIONS];
    ServiceDesk desks[NUM_DESKS];

    int pay_queue[MAX_CLIENTS];
    int pay_queue_len;

    pid_t tech_pids[NUM_STATIONS];
    pid_t desk_pids[NUM_DESKS];
    pid_t cashier_pid;
} SharedState;

#endif