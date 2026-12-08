#ifndef WORKER_H
#define WORKER_H

#include "common.h"
#include "queue.h"
#include "task.h"

// Workers are the only threads that touch the disk.


// Creates the Task Queue and starts n worker threads
int  workers_start(int n, int queue_cap);

// Client thread: pushes a task for the workers
int  submit_task(Task *t);

// Shutdown: closes the Task Queue, waits for all workers to exit, frees everything.
void workers_stop(void);

#endif
