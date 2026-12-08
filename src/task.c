#include "task.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>



Task *task_new(Command cmd, const char *user, const char *filename, char *payload, size_t payload_len)
{
    // calloc sets every field to 0 / NULL
    Task *t = calloc(1, sizeof(Task));
    if (t == NULL) {
        perror("calloc");
        free(payload);
        return NULL;
    }

    t->cmd = cmd;
    //copy user name and file name in task struct
    snprintf(t->user, sizeof(t->user), "%s", user);
    if (filename != NULL){
        snprintf(t->filename, sizeof(t->filename), "%s", filename);
    }
    t->payload = payload;
    t->payload_len = payload_len;
    t->status = ST_IO;

    pthread_mutex_init(&t->lock, NULL);
    pthread_cond_init(&t->done_cv, NULL);
    return t;
}


//the client thread sleeps until a worker has finished the task
void task_wait(Task *t)
{
    pthread_mutex_lock(&t->lock);

    // check the flag, not just the signal: if the worker finished before
    // we got here, done is already 1 and we do not wait at all
    while (!t->done){
        pthread_cond_wait(&t->done_cv, &t->lock);
    }
    pthread_mutex_unlock(&t->lock);
}

//worker marks as complete and wakes the waiting client thread
void task_complete(Task *t)
{
    pthread_mutex_lock(&t->lock);
    t->done = 1;
    pthread_cond_signal(&t->done_cv);
    pthread_mutex_unlock(&t->lock);
    // the worker must not touch t after this. the client may free it
}


//client thread frees the task, its payload and its result
void task_free(Task *t)
{
    if (t == NULL){
        return;
    }

    free(t->payload);
    free(t->result);
    pthread_cond_destroy(&t->done_cv);
    pthread_mutex_destroy(&t->lock);
    free(t);
}
