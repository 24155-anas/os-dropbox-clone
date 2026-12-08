// net.h -- socket helpers.
//
// One recv() can return half a command, or two commands glued together.
// SocketConn keeps the extra bytes in buf so the next read can use them.
// conn_read_line() reads one command line, conn_read_bytes() reads the raw
// bytes of an UPLOAD/DOWNLOAD (used in session.c and client.c).

#ifndef NET_H
#define NET_H

#include <stddef.h>
#include "common.h"

// Creates a TCP socket listening on the given port.
// Returns the listening fd, or -1 on error.
int make_listen_socket(int port);



// Client side: connects to host:port (e.g. "localhost", "9000").
// Returns the connected fd, or -1 on error.
int connect_to_server(const char *host, const char *port);

int send_all(int fd, const void *buf, size_t len);

int recv_all(int fd, void *buf, size_t len);

// One client connection: the socket plus bytes received but not used yet.
typedef struct {
    int fd;
    char buf[SESS_BUF_SIZE];  // leftover bytes from earlier recv() calls
    size_t len;                 // how many bytes in buf are still unused
} SocketConn;



// Starts a SocketConn for a socket, with an empty buffer.
void conn_init(SocketConn *c, int fd);

int conn_read_line(SocketConn *c, char *line, size_t max);
int conn_read_bytes(SocketConn *c, void *dst, size_t n);

#endif
