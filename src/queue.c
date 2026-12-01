#include "queue.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

int queue_init(Queue *q, size_t cap)
{
    int rc;

    if (q == NULL || cap == 0) {
        fprintf(stderr, "error: queue_init: capacity must be at least 1\n");
        return -1;
    }

    memset(q, 0, sizeof *q);

    q->items = calloc(cap, sizeof *q->items);
    if (q->items == NULL) {
        fprintf(stderr, "error: queue_init: out of memory for %zu slots\n", cap);
        return -1;
    }
    q->cap = cap;

    /* pthread_* functions return an error number; they do not set errno. */
    if ((rc = pthread_mutex_init(&q->lock, NULL)) != 0) {
        fprintf(stderr, "error: queue_init: pthread_mutex_init: %s\n", strerror(rc));
        free(q->items);
        q->items = NULL;
        return -1;
    }
    if ((rc = pthread_cond_init(&q->not_empty, NULL)) != 0) {
        fprintf(stderr, "error: queue_init: pthread_cond_init(not_empty): %s\n", strerror(rc));
        pthread_mutex_destroy(&q->lock);
        free(q->items);
        q->items = NULL;
        return -1;
    }
    if ((rc = pthread_cond_init(&q->not_full, NULL)) != 0) {
        fprintf(stderr, "error: queue_init: pthread_cond_init(not_full): %s\n", strerror(rc));
        pthread_cond_destroy(&q->not_empty);
        pthread_mutex_destroy(&q->lock);
        free(q->items);
        q->items = NULL;
        return -1;
    }
    return 0;
}

int queue_push(Queue *q, void *item)
{
    pthread_mutex_lock(&q->lock);

    /* Wait while full. The `|| q->closed` term is what lets a producer that
       is blocked here at shutdown wake up and fail instead of hanging. */
    while (q->count == q->cap && !q->closed) {
        q->push_blocks++;
        pthread_cond_wait(&q->not_full, &q->lock);
    }

    if (q->closed) {                 /* refuse: caller still owns the item */
        pthread_mutex_unlock(&q->lock);
        return -1;
    }

    q->items[q->tail] = item;
    q->tail = (q->tail + 1) % q->cap;
    q->count++;
    q->total_pushed++;
    if (q->count > q->peak_count)
        q->peak_count = q->count;

    pthread_cond_signal(&q->not_empty);
    pthread_mutex_unlock(&q->lock);
    return 0;
}

int queue_pop(Queue *q, void **out)
{
    pthread_mutex_lock(&q->lock);

    while (q->count == 0 && !q->closed) {
        q->pop_blocks++;
        pthread_cond_wait(&q->not_empty, &q->lock);
    }

    if (q->count == 0) {             /* closed AND drained */
        pthread_mutex_unlock(&q->lock);
        return 0;
    }

    *out = q->items[q->head];
    q->items[q->head] = NULL;        /* not required; helps debugging */
    q->head = (q->head + 1) % q->cap;
    q->count--;
    q->total_popped++;

    pthread_cond_signal(&q->not_full);
    pthread_mutex_unlock(&q->lock);
    return 1;
}

void queue_close(Queue *q)
{
    pthread_mutex_lock(&q->lock);
    q->closed = 1;
    /* BROADCAST, not signal: every blocked thread must re-test its predicate.
       A signal would wake one and leave the rest blocked, and the join in
       main() would hang forever. */
    pthread_cond_broadcast(&q->not_empty);
    pthread_cond_broadcast(&q->not_full);
    pthread_mutex_unlock(&q->lock);
}

void queue_destroy(Queue *q)
{
    if (q == NULL || q->items == NULL)
        return;                      /* never initialised, or already gone */

    pthread_cond_destroy(&q->not_full);
    pthread_cond_destroy(&q->not_empty);
    pthread_mutex_destroy(&q->lock);
    free(q->items);
    q->items = NULL;
    q->cap = q->count = 0;
}

void queue_stats(Queue *q, QueueStats *out)
{
    pthread_mutex_lock(&q->lock);
    out->peak_count   = q->peak_count;
    out->total_pushed = q->total_pushed;
    out->total_popped = q->total_popped;
    out->push_blocks  = q->push_blocks;
    out->pop_blocks   = q->pop_blocks;
    pthread_mutex_unlock(&q->lock);
}

size_t queue_count(Queue *q)
{
    size_t n;
    pthread_mutex_lock(&q->lock);
    n = q->count;
    pthread_mutex_unlock(&q->lock);
    return n;
}