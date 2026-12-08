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



int queue_init(Queue *q, size_t cap);
int queue_push(Queue *q, void *item);
int queue_pop(Queue *q, void **out);
void queue_close(Queue *q);
void queue_destroy(Queue *q);
void queue_stats(Queue *q, QueueStats *out);
size_t queue_count(Queue *q);

#endif 