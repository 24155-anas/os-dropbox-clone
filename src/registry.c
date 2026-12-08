#include "registry.h"
#include "common.h"

#include <pthread.h>
#include <stdio.h>
#include <sys/socket.h>

// used[i] == 1 means fds[i] holds a live client socket
static int fds[FD_REGISTRY_MAX];
static int used[FD_REGISTRY_MAX];
static int stopping = 0;
static pthread_mutex_t registry_lock = PTHREAD_MUTEX_INITIALIZER;

int registry_add(int fd)
{
    pthread_mutex_lock(&registry_lock);

    for (int i = 0; i < FD_REGISTRY_MAX; i++) {
        if (!used[i]) {
            fds[i] = fd;
            used[i] = 1;

            // shutdown already happened: end this session at once
            if (stopping) {
                shutdown(fd, SHUT_RDWR);
            }
            pthread_mutex_unlock(&registry_lock);
            return 0;
        }
    }

    pthread_mutex_unlock(&registry_lock);
    fprintf(stderr, "error: registry is full\n");
    return -1;
}

void registry_remove(int fd)
{
    pthread_mutex_lock(&registry_lock);

    for (int i = 0; i < FD_REGISTRY_MAX; i++) {
        if (used[i] && fds[i] == fd) {
            used[i] = 0;
            break;
        }
    }

    pthread_mutex_unlock(&registry_lock);
}

void registry_shutdown_all(void)
{
    pthread_mutex_lock(&registry_lock);

    stopping = 1;
    for (int i = 0; i < FD_REGISTRY_MAX; i++) {
        if (used[i]) {
            // wakes the thread blocked in recv() on this socket
            shutdown(fds[i], SHUT_RDWR);
        }
    }

    pthread_mutex_unlock(&registry_lock);
}
