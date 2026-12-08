#include "common.h"
#include "net.h"
#include "queue.h"
#include "registry.h"
#include "userdb.h"
#include "session.h"
#include "storage.h"
#include "worker.h"

#include <errno.h>
#include <pthread.h>
#include <semaphore.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>

//static means the variable is only visible in this file

static Queue client_q;
static int listen_fd;

// the signal handler sets the flag and posts the
// semaphore. The stop thread waits on the semaphore and wakes everyone.
static volatile sig_atomic_t stopping = 0;
static sem_t stop_sem;

// Reads a whole-number option value
static int parse_int(const char *s, int lo, int hi, int *out)
{
    char *end;
    errno = 0;
    long v = strtol(s, &end, 10);
    if (end == s || *end != '\0' || errno == ERANGE || v < lo || v > hi) {
        return -1;
    }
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


// Runs when Ctrl+C (SIGINT) or kill (SIGTERM) arrives.
// Only signal-safe calls are allowed here, so no locks and no printf.
static void on_signal(int sig)
{
    (void)sig;
    int saved = errno;
    stopping = 1;
    sem_post(&stop_sem);
    errno = saved;
}

// Sleeps until a signal arrives, then wakes every blocked thread.
static void *stop_thread(void *arg)
{
    (void)arg;
    //sleeps on sem until it is posted by the signal
    while (sem_wait(&stop_sem) < 0) {
        if (errno != EINTR) {
            perror("sem_wait");
            break;
        }
    }

    fprintf(stderr, "shutting down...\n");

    //close the listen socket, so the main thread's accept() returns -1
    shutdown(listen_fd, SHUT_RDWR);
    //close the client queue, so the client client_threads' queue_pop() returns
    queue_close(&client_q);
    //close all the client sockets, so the client client_threads recv() returns
    registry_shutdown_all();
    return NULL;
}




static void *client_thread(void *arg)
{
    (void)arg;
    void *item;

    // queue_pop returns 0 when the queue is closed and empty
    while (queue_pop(&client_q, &item)) {
        int fd = (int)(intptr_t)item;

        if (registry_add(fd) == 0) {
            session_run(fd);
            registry_remove(fd);
        }
        close(fd);
    }
    return NULL;
}



int main(int argc, char **argv)
{
    Config cfg;

    //parse cmd args
    if (parse_args(argc, argv, &cfg) < 0) {
        return EXIT_FAILURE;
    }

    // writing to a socket the client already closed must not kill the server
    signal(SIGPIPE, SIG_IGN);

    // load the metadata from disk before anyone can use it
    if (storage_init(STORAGE_ROOT) < 0) {
        return EXIT_FAILURE;
    }

    // load the users saved by earlier runs (storage/ exists now)
    if (userdb_load(USERS_DB) < 0) {
        storage_destroy();
        return EXIT_FAILURE;
    }

    if (queue_init(&client_q, cfg.queue_cap) < 0) {
        storage_destroy();
        return EXIT_FAILURE;
    }

    //server socket 
    listen_fd = make_listen_socket(cfg.port);
    if (listen_fd < 0) {
        queue_destroy(&client_q);
        storage_destroy();
        return EXIT_FAILURE;
    }

    // signal handler and stop thread, before any other thread starts
    if (sem_init(&stop_sem, 0, 0) < 0) {
        perror("sem_init");
        close(listen_fd);
        queue_destroy(&client_q);
        storage_destroy();
        return EXIT_FAILURE;
    }


//instll the handler
    struct sigaction sa;
    memset(&sa, 0, sizeof(sa));
    sa.sa_handler = on_signal;
    sigemptyset(&sa.sa_mask);
    if (sigaction(SIGINT, &sa, NULL) < 0 || sigaction(SIGTERM, &sa, NULL) < 0) {
        perror("sigaction");
        sem_destroy(&stop_sem);
        close(listen_fd);
        queue_destroy(&client_q);
        storage_destroy();
        return EXIT_FAILURE;
    }


    //stopper thread
    pthread_t stopper;
    int rc = pthread_create(&stopper, NULL, stop_thread, NULL);
    if (rc != 0) {
        // pthread functions return the error code, they don't set errno
        fprintf(stderr, "pthread_create: %s\n", strerror(rc));
        sem_destroy(&stop_sem);
        close(listen_fd);
        queue_destroy(&client_q);
        storage_destroy();
        return EXIT_FAILURE;
    }

    // workers first
    int workers_ok = 1;
    if (workers_start(cfg.n_workers, cfg.queue_cap) < 0) {
        workers_ok = 0;
        stopping = 1;
    }

    //client thread pool
    pthread_t *client_threads = malloc(cfg.n_client_threads * sizeof(pthread_t));
    int started = 0;
    if (client_threads == NULL) {
        perror("malloc");
        stopping = 1;
    }
    while (!stopping && started < cfg.n_client_threads) {
        rc = pthread_create(&client_threads[started], NULL, client_thread, NULL);
        if (rc != 0) {
            fprintf(stderr, "pthread_create: %s\n", strerror(rc));
            stopping = 1;
        }
        else {
            started++;
        }
    }

    if (!stopping) {
        printf("server listening on port %d\n", cfg.port);
    }

    // accept loop
    while (!stopping) {
        int fd = accept(listen_fd, NULL, NULL);
        if (fd < 0) {
            if (stopping) {
                break;      // woken up by Ctrl+C
            }
            if (errno != EINTR) {
                // one failed accept must never stop the server
                perror("accept");
            }
            continue;
        }

        // blocks while the queue is full (backpressure).
        // after a successful push the client thread owns the fd.
        if (queue_push(&client_q, (void *)(intptr_t)fd) < 0) {
            close(fd);  // queue closed, we still own the fd
            break;
        }
    }

    // make sure the stop thread runs even if we got here because of an
    // error, then wait for it: after this, nobody uses listen_fd
    sem_post(&stop_sem);
    pthread_join(stopper, NULL);
    close(listen_fd);

    // all sessions end; client client_threads leave once the queue is empty
    queue_close(&client_q);
    for (int i = 0; i < started; i++) {
        pthread_join(client_threads[i], NULL);
    }
    free(client_threads);

    if (workers_ok) {
        workers_stop();
    }
    storage_destroy();

    queue_destroy(&client_q);
    sem_destroy(&stop_sem);
    fprintf(stderr, "server stopped\n");
    
    return EXIT_SUCCESS;
}
