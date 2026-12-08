// client.c -- command-line client for the file storage server.
//
// Usage: ./fsclient <host> <port>
//
// Reads commands from stdin, one per line, sends them to the server and
// prints every reply line. So it can be used by hand or from a script:
//     printf 'LOGIN alice pw\nLIST\nQUIT\n' | ./fsclient localhost 9000
//
//   UPLOAD <file>    reads the local file and sends it with its size
//   DOWNLOAD <file>  saves the received bytes to a local file of that name
//   LIST             prints the "OK <n>" line and the n file lines
//   anything else    sent as typed; one reply line is printed
//
// Errors of the client itself go to stderr, starting with "client:".

#include "common.h"
#include "net.h"

#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

// Reads one reply line from the server and prints it.
// Returns 0 on success, -1 if the server closed the connection.
static int read_reply(SocketConn *c, char *line, size_t max)
{
    if (conn_read_line(c, line, max) < 0) {
        fprintf(stderr, "client: connection closed by server\n");
        return -1;
    }
    printf("%s\n", line);
    return 0;
}

// Sends one line (adds the '\n'). Returns 0 on success, -1 on error.
static int send_line(int fd, const char *text)
{
    char out[MAX_LINE + 1];
    int len = snprintf(out, sizeof(out), "%s\n", text);
    return send_all(fd, out, len);
}

// If reply is "OK <number>", stores the number and returns 1. Otherwise 0.
static int parse_ok_number(const char *reply, size_t *out)
{
    if (strncmp(reply, "OK ", 3) != 0)
        return 0;

    const char *digits = reply + 3;
    if (*digits == '\0')
        return 0;
    for (const char *p = digits; *p != '\0'; p++)
        if (*p < '0' || *p > '9')
            return 0;

    *out = strtoul(digits, NULL, 10);
    return 1;
}

// Reads a whole local file into memory. Returns the bytes (caller frees)
// and its size in *size, or NULL on error.
static char *read_local_file(const char *name, size_t *size)
{
    int fd = open(name, O_RDONLY);
    if (fd < 0) {
        fprintf(stderr, "client: %s: %s\n", name, strerror(errno));
        return NULL;
    }

    struct stat sb;
    if (fstat(fd, &sb) < 0 || !S_ISREG(sb.st_mode)) {
        fprintf(stderr, "client: %s: not a regular file\n", name);
        close(fd);
        return NULL;
    }

    *size = sb.st_size;
    char *data = malloc(*size + 1);   // +1 so an empty file still gets memory
    if (data == NULL) {
        perror("client: malloc");
        close(fd);
        return NULL;
    }

    // read() may return fewer bytes than asked, so loop
    size_t done = 0;
    while (done < *size) {
        ssize_t n = read(fd, data + done, *size - done);
        if (n < 0 && errno == EINTR)
            continue;
        if (n <= 0) {
            fprintf(stderr, "client: %s: read failed\n", name);
            free(data);
            close(fd);
            return NULL;
        }
        done += n;
    }

    close(fd);
    return data;
}

// Writes bytes to a local file (creates or replaces it). 0 = ok, -1 = error.
static int write_local_file(const char *name, const char *data, size_t size)
{
    int fd = open(name, O_WRONLY | O_CREAT | O_TRUNC, 0644);
    if (fd < 0) {
        fprintf(stderr, "client: %s: %s\n", name, strerror(errno));
        return -1;
    }

    size_t done = 0;
    while (done < size) {
        ssize_t n = write(fd, data + done, size - done);
        if (n < 0 && errno == EINTR)
            continue;
        if (n < 0) {
            fprintf(stderr, "client: %s: write failed\n", name);
            close(fd);
            return -1;
        }
        done += n;
    }

    if (close(fd) < 0) {
        perror("client: close");
        return -1;
    }
    return 0;
}

// UPLOAD <name>: sends "UPLOAD <name> <size>" and then the file bytes.
// Returns 0 to go on, -1 if the connection is gone.
static int do_upload(SocketConn *c, const char *name)
{
    size_t size;
    char *data = read_local_file(name, &size);
    if (data == NULL)
        return 0;   // local problem: nothing was sent, keep going

    char header[MAX_LINE];
    snprintf(header, sizeof(header), "UPLOAD %s %zu", name, size);

    if (send_line(c->fd, header) < 0 || send_all(c->fd, data, size) < 0) {
        fprintf(stderr, "client: send failed\n");
        free(data);
        return -1;
    }
    free(data);

    char reply[MAX_LINE];
    return read_reply(c, reply, sizeof(reply));
}

// DOWNLOAD <name>: on "OK <size>", reads <size> bytes and saves them
// to a local file called <name>.
static int do_download(SocketConn *c, const char *line, const char *name)
{
    if (send_line(c->fd, line) < 0)
        return -1;

    char reply[MAX_LINE];
    if (read_reply(c, reply, sizeof(reply)) < 0)
        return -1;

    size_t size;
    if (!parse_ok_number(reply, &size))
        return 0;   // an error reply such as ERR NOTFOUND: no bytes follow

    if (size > MAX_FILE_SIZE) {
        fprintf(stderr, "client: server sent a size that is too big\n");
        return -1;
    }

    char *data = malloc(size + 1);
    if (data == NULL) {
        perror("client: malloc");
        return -1;
    }
    if (conn_read_bytes(c, data, size) < 0) {
        fprintf(stderr, "client: connection closed during download\n");
        free(data);
        return -1;
    }

    write_local_file(name, data, size);
    free(data);
    return 0;
}

// LIST: prints "OK <n>" and then the n lines that follow it.
static int do_list(SocketConn *c, const char *line)
{
    if (send_line(c->fd, line) < 0)
        return -1;

    char reply[MAX_LINE];
    if (read_reply(c, reply, sizeof(reply)) < 0)
        return -1;

    size_t n;
    if (!parse_ok_number(reply, &n))
        return 0;   // an error reply: no lines follow

    for (size_t i = 0; i < n; i++)
        if (read_reply(c, reply, sizeof(reply)) < 0)
            return -1;
    return 0;
}

// Any other command: send it as typed, print one reply line.
static int do_simple(SocketConn *c, const char *line)
{
    if (send_line(c->fd, line) < 0)
        return -1;

    char reply[MAX_LINE];
    return read_reply(c, reply, sizeof(reply));
}

int main(int argc, char **argv)
{
    if (argc != 3) {
        fprintf(stderr, "usage: %s <host> <port>\n", argv[0]);
        return EXIT_FAILURE;
    }

    // writing to a closed connection must not kill the client
    signal(SIGPIPE, SIG_IGN);

    // print each reply line at once, even when stdout is a pipe or file
    setvbuf(stdout, NULL, _IOLBF, 0);

    int fd = connect_to_server(argv[1], argv[2]);
    if (fd < 0)
        return EXIT_FAILURE;

    SocketConn conn;
    conn_init(&conn, fd);

    char line[MAX_LINE];
    int rc = 0;

    while (rc == 0 && fgets(line, sizeof(line), stdin) != NULL) {
        // strip the "\n" (and "\r" from Windows-style files)
        line[strcspn(line, "\r\n")] = '\0';
        if (line[0] == '\0')
            continue;   // skip empty lines

        // look at the first two words, on a copy (strtok_r changes it)
        char copy[MAX_LINE];
        snprintf(copy, sizeof(copy), "%s", line);
        char *save;
        char *cmd = strtok_r(copy, " ", &save);
        char *arg = strtok_r(NULL, " ", &save);
        char *extra = strtok_r(NULL, " ", &save);
        if (cmd == NULL)
            continue;   // line of only spaces

        if (strcmp(cmd, "UPLOAD") == 0 && arg != NULL && extra == NULL) {
            rc = do_upload(&conn, arg);
        }
        else if (strcmp(cmd, "DOWNLOAD") == 0 && arg != NULL && extra == NULL) {
            rc = do_download(&conn, line, arg);
        }
        else if (strcmp(cmd, "LIST") == 0 && arg == NULL) {
            rc = do_list(&conn, line);
        }
        else if (strcmp(cmd, "QUIT") == 0 && arg == NULL) {
            do_simple(&conn, line);
            break;
        }
        else {
            // SIGNUP, LOGIN, DELETE, and anything the server should judge
            rc = do_simple(&conn, line);
        }
    }

    close(fd);
    return rc == 0 ? EXIT_SUCCESS : EXIT_FAILURE;
}
