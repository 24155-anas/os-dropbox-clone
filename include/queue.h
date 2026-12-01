/*
 * queue.h -- bounded thread-safe producer/consumer queue.
 *
 * ONE implementation, TWO instances in this server:
 *   - the Client Queue, holding accepted socket descriptors
 *   - the Task Queue,   holding Task pointers
 * It therefore stores void*, and the caller casts.
 *
 * Correctness rules this implementation obeys (see report section 1):
 *   1. Every wait is a `while` loop over a predicate held in shared state,
 *      never an `if`: wake-ups can be spurious and another consumer may
 *      take the item first.
 *   2. Shared state is changed and signalled while the mutex is held.
 *   3. queue_close() exists and BROADCASTS to both condition variables, so
 *      no thread can stay blocked here at shutdown (Task 7).
 */
#ifndef QUEUE_H
#define QUEUE_H

#include <pthread.h>
#include <stddef.h>

typedef struct {
    void   **items;             /* ring buffer, cap entries, heap-allocated  */
    size_t   head;              /* next slot to pop                          */
    size_t   tail;              /* next slot to push                         */
    size_t   count;             /* entries currently held                    */
    size_t   cap;               /* ring size, fixed at init                  */
    int      closed;            /* set once, by queue_close()                */

    /* Statistics, guarded by the same mutex. Used for the report's
       backpressure evidence; they are not needed for correctness. */
    size_t   peak_count;        /* high-water mark of count                  */
    size_t   total_pushed;
    size_t   total_popped;
    size_t   push_blocks;       /* times a producer had to wait (queue full) */
    size_t   pop_blocks;        /* times a consumer had to wait (queue empty)*/

    pthread_mutex_t lock;
    pthread_cond_t  not_empty;  /* consumers wait here                       */
    pthread_cond_t  not_full;   /* producers wait here                       */
} Queue;

typedef struct {
    size_t peak_count, total_pushed, total_popped, push_blocks, pop_blocks;
} QueueStats;

/* Returns 0 on success, -1 on failure (cap == 0, or a pthread/alloc error). */
int  queue_init(Queue *q, size_t cap);

/*
 * Blocks while the queue is full. Returns 0 if the item was enqueued,
 * -1 if the queue is closed (the item was NOT enqueued; the caller still
 * owns it and must dispose of it).
 */
int  queue_push(Queue *q, void *item);

/*
 * Blocks while the queue is empty and open. Returns 1 and stores the item in
 * *out if one was dequeued, or 0 if the queue is closed AND drained.
 *
 * Note the out-parameter: unlike a NULL-sentinel API, this lets a legitimate
 * item be 0 or NULL, which matters because socket descriptor 0 and a
 * close signal would otherwise be indistinguishable.
 */
int  queue_pop(Queue *q, void **out);

/*
 * Marks the queue closed and wakes EVERY blocked thread. Idempotent.
 * After this, push fails immediately and pop drains the remaining items
 * before it starts returning 0.
 */
void queue_close(Queue *q);

/* Frees the ring and destroys the primitives. Call only after every thread
   that touches this queue has been joined. Does not free the items. */
void queue_destroy(Queue *q);

/* Snapshot of the statistics, taken under the lock. */
void queue_stats(Queue *q, QueueStats *out);

/* Current occupancy; for assertions and logging only. */
size_t queue_count(Queue *q);

#endif /* QUEUE_H */