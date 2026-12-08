// registry.h, list of the client sockets that are being served right now.
//
// On shutdown, a client thread may be stuck in recv() waiting for a client
// that sends nothing. Closing a queue does not wake it. shutdown() on its
// socket does: recv() then returns 0, as if the client had disconnected.
// So we keep every live client socket here, to shut them all down at once.



#ifndef REGISTRY_H
#define REGISTRY_H

// Client thread, before serving fd. Returns 0, or -1 if the list is full.
// If shutdown already started, the fd is shut down right away.
int registry_add(int fd);

// Client thread, after serving fd. Must be called BEFORE close(fd).
void registry_remove(int fd);

// Stop thread: shuts down every socket in the list.
void registry_shutdown_all(void);

#endif
