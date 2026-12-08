#include "worker.h"
#include "storage.h"

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// static: only this file can touch the Task Queue and the threads


static Queue task_queue;
static pthread_t *worker_threads;
static int n_workers;

static const char *cmd_name(Command cmd)
{
    switch (cmd) {
        case CMD_UPLOAD:   return "UPLOAD";
        case CMD_DOWNLOAD: return "DOWNLOAD";
        case CMD_DELETE:   return "DELETE";
        case CMD_LIST:     return "LIST";
    }
    return "?";
}

// Does the file work for one task and fills in t->status and t->result.
static void execute(int id, Task *t)
{
    switch (t->cmd) {
        case CMD_UPLOAD:
            t->status = storage_upload(t->user, t->filename, t->payload, t->payload_len);
            break;
        case CMD_DOWNLOAD:
            t->status = storage_download(t->user, t->filename, &t->result, &t->result_len);
            break;
        case CMD_DELETE:
            t->status = storage_delete(t->user, t->filename);
            break;
        case CMD_LIST:
            t->status = storage_list(t->user, &t->result, &t->result_len);
            break;
    }

    printf("worker %d: %s %s for %s -> %s\n", id, cmd_name(t->cmd), t->filename,
           t->user, status_line(t->status));
}

static void *worker_thread(void *arg)
{
    int id = (int)(intptr_t)arg;
    void *item;

    while (queue_pop(&task_queue, &item)) {   // 0 = queue closed and empty
        Task *t = item;
        execute(id, t);       // fills t->status and t->result
        task_complete(t);     // wakes the client; don't touch t after this
    }
    return NULL;
}

int workers_start(int n, int queue_cap)
{
    if (queue_init(&task_queue, queue_cap) < 0)
        return -1;

    worker_threads = malloc(n * sizeof(pthread_t));
    if (worker_threads == NULL) {
        perror("malloc");
        queue_destroy(&task_queue);
        return -1;
    }

    for (int i = 0; i < n; i++) {
        int rc = pthread_create(&worker_threads[i], NULL, worker_thread, (void *)(intptr_t)i);
        if (rc != 0) {
            fprintf(stderr, "pthread_create: %s\n", strerror(rc));
            n_workers = i;      // stop the ones that did start
            workers_stop();
            return -1;
        }
    }

    n_workers = n;
    return 0;
}


int submit_task(Task *t)
{
    return queue_push(&task_queue, t);   // blocks while the queue is full
}

void workers_stop(void)
{
    // workers finish the tasks still in the queue, then queue_pop returns 0
    queue_close(&task_queue);
    for (int i = 0; i < n_workers; i++)
        pthread_join(worker_threads[i], NULL);

    free(worker_threads);
    worker_threads = NULL;
    queue_destroy(&task_queue);
}
