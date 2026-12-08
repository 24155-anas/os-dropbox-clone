#include "net.h"
#include <errno.h>
#include <arpa/inet.h>
#include <stdlib.h>
#include <netinet/in.h>
#include <stdio.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>


//used in main.c/server to create a listening socket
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


//used in client.c to connect to server
int connect_to_server(const char *host, const char *port)
{
    // "localhost" is a name, inet_pton only understands numbers like "127.0.0.1"
    if (strcmp(host, "localhost") == 0) {
        host = "127.0.0.1";
    }

    int port_num = atoi(port);
    if (port_num <= 0 || port_num > 65535) {
        fprintf(stderr, "bad port: %s\n", port);
        return -1;
    }

    // fill in the server address, same as in make_listen_socket
    struct sockaddr_in addr;
    memset(&addr, 0, sizeof(addr));
    addr.sin_family = AF_INET;
    addr.sin_port = htons(port_num);

    // turn the text "127.0.0.1" into the 4-byte address
    if (inet_pton(AF_INET, host, &addr.sin_addr) != 1) {
        fprintf(stderr, "bad address: %s\n", host);
        return -1;
    }

    int fd = socket(AF_INET, SOCK_STREAM, 0);
    if (fd < 0) {
        perror("socket");
        return -1;
    }

    if (connect(fd, (struct sockaddr *)&addr, sizeof(addr)) < 0) {
        perror("connect");
        close(fd);
        return -1;
    }

    return fd;
}


//helpers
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
void conn_init(SocketConn *c, int fd)
{
    c->fd = fd;
    c->len = 0;
}



// Removes the first n bytes of buf and moves the rest to the front.
static void drop_bytes(SocketConn *c, size_t n)
{
    memmove(c->buf, c->buf + n, c->len - n);
    c->len -= n;
}

int conn_read_line(SocketConn *c, char *line, size_t max)
{
    while (1) {
        // look for '\n' in the bytes we already have
        for (size_t i = 0; i < c->len; i++) {
            if (c->buf[i] == '\n') {
                if (i >= max) {
                    return -1;   // line too long for the caller's array
                }

                // copy the line out, without the '\n'
                memcpy(line, c->buf, i);
                line[i] = '\0';

                // also remove '\r' (lines ending in "\r\n")
                if (i > 0 && line[i - 1] == '\r') {
                    line[i - 1] = '\0';
                }

                // remove the line and its '\n' from buf, keep the rest
                drop_bytes(c, i + 1);
                return 0;
            }
        }

        // no '\n' yet and no room left: the line is too long
        if (c->len >= max || c->len == sizeof(c->buf)) {
            return -1;
        }

        // read more bytes onto the end of buf, then look again
        ssize_t n = recv(c->fd, c->buf + c->len, sizeof(c->buf) - c->len, 0);
        if (n < 0 && errno == EINTR) {
            continue;   // interrupted by a signal, try again
        }
        if (n <= 0) {
            return -1;  // error, or the other side closed the connection
        }
        c->len += n;
    }
}

int conn_read_bytes(SocketConn *c, void *dst, size_t n)
{
    // first take the bytes already waiting in buf
    size_t take = c->len;
    if (take > n) {
        take = n;
    }
    memcpy(dst, c->buf, take);
    drop_bytes(c, take);

    // then read the rest straight from the socket
    return recv_all(c->fd, (char *)dst + take, n - take);
}
