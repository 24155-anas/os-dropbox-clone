#ifndef TASK_H
#define TASK_H

#include "common.h"

#include <pthread.h>
#include <stddef.h>

// Ownership rule:
//   the client thread creates the Task and frees it after replying.
//   payload is malloc'd by the client thread, result by the worker;
//   task_free() frees both. The worker never frees anything.

typedef enum { CMD_UPLOAD, CMD_DOWNLOAD, CMD_DELETE, CMD_LIST } Command;

typedef struct {
    // ---- filled in by the client thread ----
    Command cmd;
    char    user[MAX_USER_LEN + 1];
    char    filename[MAX_FNAME_LEN + 1];   // empty for LIST
    char   *payload;                        // UPLOAD: the file bytes
    size_t  payload_len;

    // ---- filled in by the worker ----
    Status  status;                         // ST_OK, ST_NOTFOUND, ST_QUOTA, ...
    char   *result;                         // DOWNLOAD: file bytes, LIST: the text
    size_t  result_len;

    // ---- the "done" signal ----
    pthread_mutex_t lock;
    pthread_cond_t  done_cv;
    int             done;                   // 0 = still working, 1 = finished
} Task;

// Creates a task. Takes ownership of payload. filename is NULL for LIST.
// Returns NULL if out of memory.
Task *task_new(Command cmd, const char *user, const char *filename,
               char *payload, size_t payload_len);

// Client thread: sleeps until a worker has finished the task.
void task_wait(Task *t);

// Worker: marks the task finished and wakes the waiting client thread.
void task_complete(Task *t);

// Client thread: frees the task, its payload and its result.
void task_free(Task *t);

#endif
