// Tests for src/queue.c
// Build and run: make queue_test && ./queue_test

#include "queue.h"

#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <unistd.h>

int failures = 0;

void check(int ok, const char *msg)
{
    if (!ok) {
        printf("  FAIL: %s\n", msg);
        failures++;
    }
}

// the queue stores void*, so numbers are stored as pointers
void *to_item(long n) { return (void *)(intptr_t)n; }
long to_num(void *item) { return (long)(intptr_t)item; }

// ---------- test 1: items come out in the order they went in ----------
void test_order(void)
{
    printf("test 1: FIFO order\n");
    Queue q;
    void *item;

    queue_init(&q, 4);
    for (int i = 1; i <= 4; i++)
        queue_push(&q, to_item(i));

    for (int i = 1; i <= 4; i++) {
        queue_pop(&q, &item);
        check(to_num(item) == i, "items came out in the wrong order");
    }

    // push and pop many more times so the ring buffer wraps around
    for (int i = 1; i <= 20; i++) {
        queue_push(&q, to_item(i));
        queue_pop(&q, &item);
        check(to_num(item) == i, "wrong item after wrap-around");
    }

    queue_destroy(&q);
}

// ---------- test 2: many producers and consumers at once ----------
#define PRODUCERS 8
#define CONSUMERS 4
#define PER_PRODUCER 10000
#define TOTAL (PRODUCERS * PER_PRODUCER)

Queue shared_q;
int seen[TOTAL + 1];          // seen[n] = how many times n was popped
int popped[CONSUMERS];        // items popped by each consumer

void *producer(void *arg)
{
    long id = (long)arg;
    for (long i = 1; i <= PER_PRODUCER; i++)
        queue_push(&shared_q, to_item(id * PER_PRODUCER + i));  // unique numbers
    return NULL;
}

void *consumer(void *arg)
{
    long id = (long)arg;
    void *item;
    while (queue_pop(&shared_q, &item) == 1) {
        seen[to_num(item)]++;   // each number is popped once, so no race here
        popped[id]++;
    }
    return NULL;
}

void test_many_threads(void)
{
    printf("test 2: %d producers, %d consumers, queue size 4\n", PRODUCERS, CONSUMERS);
    pthread_t p[PRODUCERS], c[CONSUMERS];

    queue_init(&shared_q, 4);
    for (long i = 0; i < CONSUMERS; i++)
        pthread_create(&c[i], NULL, consumer, (void *)i);
    for (long i = 0; i < PRODUCERS; i++)
        pthread_create(&p[i], NULL, producer, (void *)i);

    for (int i = 0; i < PRODUCERS; i++)
        pthread_join(p[i], NULL);
    queue_close(&shared_q);     // producers are done, let consumers finish
    for (int i = 0; i < CONSUMERS; i++)
        pthread_join(c[i], NULL);

    int total = 0;
    for (int i = 0; i < CONSUMERS; i++)
        total += popped[i];
    check(total == TOTAL, "wrong number of items popped");

    int lost = 0, twice = 0;
    for (int n = 1; n <= TOTAL; n++) {
        if (seen[n] == 0) lost++;
        if (seen[n] > 1) twice++;
    }
    check(lost == 0, "some items were lost");
    check(twice == 0, "some items were popped twice");

    QueueStats st;
    queue_stats(&shared_q, &st);
    check(st.peak_count <= 4, "queue held more items than its size");
    check(st.push_blocks > 0, "producers never waited on a full queue");

    queue_destroy(&shared_q);
}

// ---------- test 3: close wakes threads waiting in pop ----------
Queue empty_q;

void *wait_in_pop(void *arg)
{
    (void)arg;
    void *item;
    queue_pop(&empty_q, &item);   // blocks until close
    return NULL;
}

void test_close_wakes_pop(void)
{
    printf("test 3: close wakes all threads waiting in pop\n");
    pthread_t t[5];

    queue_init(&empty_q, 4);
    for (int i = 0; i < 5; i++)
        pthread_create(&t[i], NULL, wait_in_pop, NULL);

    usleep(200000);               // give them time to start waiting
    queue_close(&empty_q);

    // if close used signal instead of broadcast, this join would hang
    for (int i = 0; i < 5; i++)
        pthread_join(t[i], NULL);

    queue_destroy(&empty_q);
}

// ---------- test 4: close wakes threads waiting in push ----------
Queue full_q;
int refused[3];

void *wait_in_push(void *arg)
{
    long id = (long)arg;
    if (queue_push(&full_q, to_item(99)) == -1)   // blocks until close
        refused[id] = 1;
    return NULL;
}

void test_close_wakes_push(void)
{
    printf("test 4: close wakes all threads waiting in push\n");
    pthread_t t[3];

    queue_init(&full_q, 2);
    queue_push(&full_q, to_item(1));
    queue_push(&full_q, to_item(2));   // queue is now full

    for (long i = 0; i < 3; i++)
        pthread_create(&t[i], NULL, wait_in_push, (void *)i);

    usleep(200000);
    queue_close(&full_q);
    for (int i = 0; i < 3; i++)
        pthread_join(t[i], NULL);

    check(refused[0] && refused[1] && refused[2], "a push on a closed queue did not fail");
    queue_destroy(&full_q);
}

// ---------- test 5: after close, remaining items still come out ----------
void test_close_drains(void)
{
    printf("test 5: closed queue still gives out its items\n");
    Queue q;
    void *item;

    queue_init(&q, 8);
    for (int i = 1; i <= 3; i++)
        queue_push(&q, to_item(i));
    queue_close(&q);

    for (int i = 1; i <= 3; i++) {
        check(queue_pop(&q, &item) == 1, "item lost after close");
        check(to_num(item) == i, "wrong item after close");
    }
    check(queue_pop(&q, &item) == 0, "pop on closed empty queue should return 0");
    check(queue_push(&q, to_item(4)) == -1, "push on closed queue should return -1");

    queue_destroy(&q);
}

// ---------- test 6: edge cases ----------
void test_edges(void)
{
    printf("test 6: edge cases\n");
    Queue q;

    check(queue_init(&q, 0) == -1, "size 0 should be rejected");

    queue_init(&q, 1);
    check(queue_push(&q, to_item(0)) == 0, "push of item 0 failed");
    void *item;
    check(queue_pop(&q, &item) == 1 && to_num(item) == 0, "item 0 (like fd 0) was lost");
    queue_close(&q);
    queue_close(&q);              // closing twice must be safe
    queue_destroy(&q);
}

int main(void)
{
    setvbuf(stdout, NULL, _IOLBF, 0);

    test_order();
    test_many_threads();
    test_close_wakes_pop();
    test_close_wakes_push();
    test_close_drains();
    test_edges();

    if (failures == 0) {
        printf("ALL TESTS PASSED\n");
        return 0;
    }
    printf("%d TESTS FAILED\n", failures);
    return 1;
}
