#include "common.h"
#include "net.h"
#include "queue.h"
#include "session.h"
#include "storage.h"
#include "worker.h"

#include <errno.h>
#include <pthread.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>

//static means the variable is only visible in this file
static Queue client_q;

// Reads a whole-number option value. Returns 0 on success, -1 on bad input.
static int parse_int(const char *s, int lo, int hi, int *out)
{
    char *end;
    errno = 0;
    long v = strtol(s, &end, 10);
    if (end == s || *end != '\0' || errno == ERANGE || v < lo || v > hi)
        return -1;
    *out = (int)v;
    return 0;
}

static int parse_args(int argc, char **argv, Config *cfg)
{
    cfg->port = DEF_PORT;
    cfg->n_client_threads = DEF_CLIENT_THREADS;
    cfg->n_workers = DEF_WORKER_THREADS;
    cfg->queue_cap = DEF_QUEUE_CAP;

    int opt, ok = 0;
    while (ok == 0 && (opt = getopt(argc, argv, "p:c:w:q:")) != -1) {
        switch (opt) {
            case 'p': ok = parse_int(optarg, 1, 65535, &cfg->port); break;
            case 'c': ok = parse_int(optarg, 1, 1024, &cfg->n_client_threads); break;
            case 'w': ok = parse_int(optarg, 1, 256, &cfg->n_workers); break;
            case 'q': ok = parse_int(optarg, 1, 65536, &cfg->queue_cap); break;
            default:  ok = -1;
        }
    }

    // bad value, unknown flag, or extra arguments left over
    if (ok < 0 || optind != argc) {
        fprintf(stderr, "usage: %s [-p port] [-c client_threads] [-w workers] [-q queue_cap]\n",
                argv[0]);
        return -1;
    }
    return 0;
}

// Client thread: takes a client fd from the queue, serves it until it
// quits or disconnects, closes it, then takes the next one.
static void *client_thread(void *arg)
{
    (void)arg;
    void *item;

    // queue_pop returns 0 when the queue is closed and empty
    while (queue_pop(&client_q, &item)) {
        int fd = (int)(intptr_t)item;
        session_run(fd);
        close(fd);
    }
    return NULL;
}

int main(int argc, char **argv)
{
    Config cfg;

    //parse cmd args
    if (parse_args(argc, argv, &cfg) < 0)
        return EXIT_FAILURE;

    // writing to a socket the client already closed must not kill the server
    signal(SIGPIPE, SIG_IGN);

    // load the metadata from disk before anyone can use it
    if (storage_init(STORAGE_ROOT) < 0)
        return EXIT_FAILURE;

    if (queue_init(&client_q, cfg.queue_cap) < 0) {
        storage_destroy();
        return EXIT_FAILURE;
    }

    int listen_fd = make_listen_socket(cfg.port);
    if (listen_fd < 0) {
        queue_destroy(&client_q);
        storage_destroy();
        return EXIT_FAILURE;
    }

    // workers first: client threads must never push a task nobody will take
    if (workers_start(cfg.n_workers, cfg.queue_cap) < 0) {
        close(listen_fd);
        queue_destroy(&client_q);
        storage_destroy();
        return EXIT_FAILURE;
    }

    // start the client thread pool
    pthread_t *threads = malloc(cfg.n_client_threads * sizeof(pthread_t));
    if (threads == NULL) {
        perror("malloc");
        workers_stop();
        close(listen_fd);
        queue_destroy(&client_q);
        storage_destroy();
        return EXIT_FAILURE;
    }
    for (int i = 0; i < cfg.n_client_threads; i++) {
        int rc = pthread_create(&threads[i], NULL, client_thread, NULL);
        if (rc != 0) {
            // pthread functions return the error code, they don't set errno
            fprintf(stderr, "pthread_create: %s\n", strerror(rc));
            return EXIT_FAILURE;
        }
    }

    printf("server listening on port %d\n", cfg.port);

    // accept loop: the main thread only accepts and pushes fds
    while (1) {
        int fd = accept(listen_fd, NULL, NULL);
        if (fd < 0) {
            // one failed accept must never stop the server
            perror("accept");
            continue;
        }

        // blocks while the queue is full (backpressure).
        // after a successful push the client thread owns the fd.
        if (queue_push(&client_q, (void *)(intptr_t)fd) < 0) {
            close(fd);  // queue closed, we still own the fd
            break;
        }
    }

    // only reached once shutdown exists (Task 7)
    close(listen_fd);
    queue_close(&client_q);
    for (int i = 0; i < cfg.n_client_threads; i++)
        pthread_join(threads[i], NULL);
    free(threads);

    // workers last: no client thread can submit a task any more
    workers_stop();
    storage_destroy();   // after the workers: nobody uses the metadata now

    queue_destroy(&client_q);
    return EXIT_SUCCESS;
}
