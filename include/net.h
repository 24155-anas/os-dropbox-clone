// net.h -- socket helpers.
//
// Why the Conn struct exists:
//
// TCP is a stream of bytes, not a stream of messages. One recv() returns
// whatever bytes have arrived so far, so it can return:
//   - several commands glued together:    "LOGIN alice pw\nLIST\nQUIT\n"
//   - half a command:                     "LOGIN al"
//   - a command plus the start of a file: "UPLOAD a.txt 10\nhellow"
//
// So after we take one line out, there may be extra bytes left over that
// belong to the NEXT command or to the upload data. Those bytes must not be
// thrown away. Conn keeps them in buf until the next read asks for them.
//
// Rule: once a socket is wrapped in a Conn, every read on it must go through
// conn_read_line() or conn_read_bytes(). Calling recv() on the fd directly
// would skip the bytes waiting in buf. Sending is unaffected: use send_all().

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

// 0 = all sent, -1 = error
int send_all(int fd, const void *buf, size_t len);

// 0 = all received, -1 = error/disconnect
int recv_all(int fd, void *buf, size_t len);

// One client connection: the socket plus bytes received but not used yet.
typedef struct {
    int    fd;
    char   buf[SESS_BUF_SIZE];  // leftover bytes from earlier recv() calls
    size_t len;                 // how many bytes in buf are still unused
} Conn;



// Starts a Conn for a socket, with an empty buffer.
void conn_init(Conn *c, int fd);

// Reads one line ending in '\n' and stores it in line (without the '\n').
// max is the size of line. Returns 0 on success, -1 on disconnect, error,
// or a line too long to fit.
int conn_read_line(Conn *c, char *line, size_t max);

// Reads exactly n bytes into dst (used for UPLOAD data).
// Returns 0 on success, -1 on disconnect or error.
int conn_read_bytes(Conn *c, void *dst, size_t n);

#endif
