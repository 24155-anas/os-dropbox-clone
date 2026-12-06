#include "net.h"
#include <errno.h>
#include <arpa/inet.h>
#include <netdb.h>
#include <netinet/in.h>
#include <stdio.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>

int make_listen_socket(int port)
{
    int fd = socket(AF_INET, SOCK_STREAM, 0);
    if (fd < 0) {
        perror("socket");
        return -1;
    }

    // allow restarting the server on the same port right away
    int one = 1;
    if (setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &one, sizeof(one)) < 0) {
        perror("setsockopt");
        close(fd);
        return -1;
    }

    struct sockaddr_in addr;
    memset(&addr, 0, sizeof(addr));
    addr.sin_family = AF_INET;
    addr.sin_port = htons(port);
    addr.sin_addr.s_addr = htonl(INADDR_ANY);

    if (bind(fd, (struct sockaddr *)&addr, sizeof(addr)) < 0) {
        perror("bind");
        close(fd);
        return -1;
    }

    if (listen(fd, SOMAXCONN) < 0) {
        perror("listen");
        close(fd);
        return -1;
    }

    return fd;
}


int connect_to_server(const char *host, const char *port)
{
    // turn "localhost" + "9000" into an address
    struct addrinfo hints, *res;
    memset(&hints, 0, sizeof(hints));
    hints.ai_family = AF_INET;
    hints.ai_socktype = SOCK_STREAM;

    int rc = getaddrinfo(host, port, &hints, &res);
    if (rc != 0) {
        // getaddrinfo has its own error codes, so no perror here
        fprintf(stderr, "getaddrinfo: %s\n", gai_strerror(rc));
        return -1;
    }

    int fd = socket(res->ai_family, res->ai_socktype, res->ai_protocol);
    if (fd < 0) {
        perror("socket");
        freeaddrinfo(res);
        return -1;
    }

    if (connect(fd, res->ai_addr, res->ai_addrlen) < 0) {
        perror("connect");
        close(fd);
        freeaddrinfo(res);
        return -1;
    }

    freeaddrinfo(res);
    return fd;
}

int send_all(int fd, const void* buf, size_t len){
    size_t total_sent = 0;
    while(total_sent < len){

        //sent() arrgs: fd, buffer, length, flags
        ssize_t sent = send(fd, (const char*)buf + total_sent, len - total_sent, 0);
        if(sent < 0){

            if(errno == EINTR) {
                // Interrupted by a signal, retry sending
                continue;
            }
            perror("send");
            return -1;
        }
        total_sent += sent;
    }

    return 0;
}

int recv_all(int fd, void* buf, size_t len){
    size_t total_received = 0;
    while(total_received < len){

        //recv() arrgs: fd, buffer, length, flags
        ssize_t received = recv(fd, (char*)buf + total_received, len - total_received, 0);
        if(received < 0){
            if(errno == EINTR) {
                // Interrupted by a signal, retry receiving
                continue;
            }
            return -1;
        }
        else if(received == 0){
            //connection closed by peer
            return -1;
        }
        total_received += received;
    }

    return 0;
}




//conn helper funcs
void conn_init(Conn *c, int fd)
{
    c->fd = fd;
    c->len = 0;
}

int conn_read_line(Conn *c, char *line, size_t max)
{
    while (1) {
        // 1. Is there already a full line in the buffer?
        char *newline = memchr(c->buf, '\n', c->len);
        if (newline != NULL) {
            size_t line_len = newline - c->buf;
            if (line_len >= max)
                return -1;  // line does not fit in the caller's array

            // copy the line out and end it with '\0'
            memcpy(line, c->buf, line_len);
            line[line_len] = '\0';

            // accept "\r\n" endings too
            if (line_len > 0 && line[line_len - 1] == '\r')
                line[line_len - 1] = '\0';

            // keep the bytes after '\n': move them to the front of buf
            size_t used = line_len + 1;
            memmove(c->buf, c->buf + used, c->len - used);
            c->len -= used;
            return 0;
        }

        // 2. No '\n' yet. If we already hold max bytes, the line is too long.
        if (c->len >= max || c->len == sizeof(c->buf))
            return -1;

        // 3. Read more bytes onto the end of buf and look again.
        ssize_t n = recv(c->fd, c->buf + c->len, sizeof(c->buf) - c->len, 0);
        if (n < 0) {
            if (errno == EINTR)
                continue;   // interrupted by a signal, try again
            return -1;
        }
        if (n == 0)
            return -1;      // client closed the connection
        c->len += n;
    }
}

int conn_read_bytes(Conn *c, void *dst, size_t n)
{
    // 1. Use the bytes already in buf first (the start of the data
    //    may have arrived together with the command line).
    size_t take = c->len < n ? c->len : n;
    memcpy(dst, c->buf, take);
    memmove(c->buf, c->buf + take, c->len - take);
    c->len -= take;

    // 2. Read whatever is still missing straight from the socket.
    if (take < n)
        return recv_all(c->fd, (char *)dst + take, n - take);
    return 0;
}
