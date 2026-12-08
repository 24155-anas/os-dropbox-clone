#include "queue.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

//return 0 on succ, -1  on flr
int queue_init(Queue *q, size_t cap)
{
    if (q == NULL || cap == 0) {
        fprintf(stderr, "error: queue_init: capacity must be at least 1\n");
        return -1;
    }

    memset(q, 0, sizeof *q);
    //allocate mem for items
    q->items = calloc(cap, sizeof *q->items);
    if (q->items == NULL) {
        fprintf(stderr, "error: queue_init: out of memory for %zu slots\n", cap);
        return -1;
    }
    q->cap = cap;


    if (pthread_mutex_init(&q->lock, NULL) != 0) {
        printf("error in pthread_mutex_init: \n)");
        free(q->items);
        q->items = NULL;
        return -1;
    }
    if (pthread_cond_init(&q->not_empty, NULL) != 0){
        printf("error in pthread_cond_init: \n)");
        pthread_mutex_destroy(&q->lock);
        free(q->items);
        q->items = NULL;
        return -1;
    }
    if (pthread_cond_init(&q->not_full, NULL) != 0) {
        printf("error in pthread_cond_init: \n)");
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

    while (q->count == q->cap && !q->closed) {
        q->push_blocks++;
        pthread_cond_wait(&q->not_full, &q->lock);
    }

    if (q->closed) {
        pthread_mutex_unlock(&q->lock);
        return -1;
    }

    q->items[q->tail] = item;
    q->tail = (q->tail + 1) % q->cap;
    q->count++;
    q->total_pushed++;
    if (q->count > q->peak_count){
        q->peak_count = q->count;
    }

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

    if (q->count == 0) {
        pthread_mutex_unlock(&q->lock);
        return 0;
    }

    *out = q->items[q->head];
    q->items[q->head] = NULL;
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

    //broadcast
    pthread_cond_broadcast(&q->not_empty);
    pthread_cond_broadcast(&q->not_full);
    pthread_mutex_unlock(&q->lock);
}

void queue_destroy(Queue *q)
{
    if (q == NULL || q->items == NULL)
        return;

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
    out->peak_count = q->peak_count;
    out->total_pushed = q->total_pushed;
    out->total_popped = q->total_popped;
    out->push_blocks = q->push_blocks;
    out->pop_blocks = q->pop_blocks;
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