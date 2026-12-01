// session.c -- talks to one client: reads commands, checks them, replies.
//
// Runs inside a client thread. It only reads from and writes to the socket;
// file work will be done by the workers through run_file_command().
//
// Decisions:
//   - An unknown command is ERR BADCMD, logged in or not. A known file
//     command (UPLOAD/DOWNLOAD/DELETE/LIST) before LOGIN is ERR NOAUTH.
//   - SIGNUP does not log you in. LOGIN while logged in switches user.
//   - When an UPLOAD is rejected, its file bytes are still read and thrown
//     away, so they are not mistaken for the next command.
//   - Passwords are never printed.

#include "session.h"
#include "auth.h"
#include "common.h"
#include "net.h"
#include "task.h"
#include "worker.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// Sends one reply line. Returns 0 on success, -1 if the client is gone.
static int reply(int fd, const char *text)
{
    char out[MAX_LINE];
    int len = snprintf(out, sizeof(out), "%s\n", text);
    return send_all(fd, out, len);
}

// Sends ok_text if s is ST_OK, otherwise the error line for s.
static int reply_status(int fd, Status s, const char *ok_text)
{
    if (s == ST_OK)
        return reply(fd, ok_text);
    return reply(fd, status_line(s));
}

// 1 if name is 1..63 chars of A-Z a-z 0-9 . _ - and is not "." or "..".
static int valid_filename(const char *name)
{
    size_t len = strlen(name);
    if (len < 1 || len > MAX_FNAME_LEN)
        return 0;
    if (strcmp(name, ".") == 0 || strcmp(name, "..") == 0)
        return 0;

    for (size_t i = 0; i < len; i++) {
        unsigned char ch = (unsigned char)name[i];
        if (!isalnum(ch) && ch != '.' && ch != '_' && ch != '-')
            return 0;
    }
    return 1;
}

// Reads a file size made only of digits. Returns 1 on success, 0 if bad.
// (strtoul alone would accept "-5" and " 12", so check the digits first.)
static int parse_size(const char *s, size_t *out)
{
    size_t len = strlen(s);
    if (len < 1 || len > 10)
        return 0;
    for (size_t i = 0; i < len; i++)
        if (!isdigit((unsigned char)s[i]))
            return 0;

    *out = strtoul(s, NULL, 10);
    return 1;
}

// Reads n bytes from the client and throws them away.
// Returns 0 on success, -1 if the client disconnected.
static int discard_bytes(Conn *c, size_t n)
{
    char junk[4096];
    while (n > 0) {
        size_t chunk = n < sizeof(junk) ? n : sizeof(junk);
        if (conn_read_bytes(c, junk, chunk) < 0)
            return -1;
        n -= chunk;
    }
    return 0;
}

// Gives a file command to the workers and waits until it is done.
// Takes ownership of payload. Returns the finished task (the caller frees it
// with task_free), or NULL if out of memory.
static Task *run_file_command(Command cmd, const char *user,
                              const char *filename, char *payload, size_t size)
{
    Task *t = task_new(cmd, user, filename, payload, size);
    if (t == NULL)
        return NULL;

    if (submit_task(t) < 0) {
        // Task Queue closed: the server is shutting down
        t->status = ST_ABORTED;
        return t;
    }

    task_wait(t);   // sleeps until a worker calls task_complete
    return t;
}

// Sends the reply for a finished task, then frees it.
// ok_text is used for UPLOAD and DELETE. DOWNLOAD and LIST also send data.
// Returns 0 on success, -1 if the client is gone.
static int send_result(int fd, Task *t, const char *ok_text)
{
    if (t == NULL)
        return reply(fd, status_line(ST_IO));

    int rc;
    if (t->status != ST_OK) {
        rc = reply(fd, status_line(t->status));
    }
    else if (t->cmd == CMD_DOWNLOAD) {
        // "OK <size>" then exactly <size> bytes
        char header[64];
        snprintf(header, sizeof(header), "OK %zu", t->result_len);
        rc = reply(fd, header);
        if (rc == 0 && t->result_len > 0)
            rc = send_all(fd, t->result, t->result_len);
    }
    else if (t->cmd == CMD_LIST) {
        // "OK <n>" then n lines "<filename> <size>"
        size_t lines = 0;
        for (size_t i = 0; i < t->result_len; i++)
            if (t->result[i] == '\n')
                lines++;

        char header[64];
        snprintf(header, sizeof(header), "OK %zu", lines);
        rc = reply(fd, header);
        if (rc == 0 && t->result_len > 0)
            rc = send_all(fd, t->result, t->result_len);
    }
    else {
        rc = reply(fd, ok_text);
    }

    task_free(t);
    return rc;
}

// UPLOAD <filename> <size>, followed by <size> raw bytes.
// Returns 0 to keep the session going, -1 to end it.
static int handle_upload(Conn *c, int logged_in, const char *user, char **words, int n)
{
    size_t size = 0;
    int size_ok = (n == 3 && parse_size(words[2], &size));

    Status st;
    if (!logged_in){
        st = ST_NOAUTH;
    }
    else if (n != 3 || !size_ok)
        st = ST_BADCMD;
    else if (!valid_filename(words[1]))
        st = ST_BADCMD;
    else if (size == 0 || size > MAX_FILE_SIZE)
        st = ST_SIZE;
    else {
        // everything is fine: read the file into memory
        char *payload = malloc(size);
        if (payload == NULL) {
            perror("malloc");
            if (discard_bytes(c, size) < 0)
                return -1;
            return reply(c->fd, status_line(ST_IO));
        }
        if (conn_read_bytes(c, payload, size) < 0) {
            // client disconnected in the middle of the upload
            free(payload);
            return -1;
        }
        Task *t = run_file_command(CMD_UPLOAD, user, words[1], payload, size);
        return send_result(c->fd, t, "OK uploaded");
    }

    // rejected: the client still sends the file bytes, so skip them
    if (size_ok && discard_bytes(c, size) < 0)
        return -1;
    return reply(c->fd, status_line(st));
}

// DOWNLOAD <filename>, DELETE <filename>, LIST.
// Returns 0 to keep the session going, -1 to end it.
static int handle_file_command(int fd, int logged_in, const char *user, char **words, int n)
{
    const char *cmd = words[0];
    int needs_name = (strcmp(cmd, "LIST") != 0);
    int expected = needs_name ? 2 : 1;

    if (!logged_in)
        return reply(fd, status_line(ST_NOAUTH));
    if (n != expected)
        return reply(fd, status_line(ST_BADCMD));
    if (needs_name && !valid_filename(words[1]))
        return reply(fd, status_line(ST_BADCMD));

    Command c = CMD_LIST;
    if (strcmp(cmd, "DOWNLOAD") == 0)
        c = CMD_DOWNLOAD;
    else if (strcmp(cmd, "DELETE") == 0)
        c = CMD_DELETE;

    Task *t = run_file_command(c, user, needs_name ? words[1] : NULL, NULL, 0);
    return send_result(fd, t, "OK deleted");
}

void session_run(int fd)
{
    Conn conn;
    conn_init(&conn, fd);

    char line[MAX_LINE];
    int logged_in = 0;
    char user[MAX_USER_LEN + 1] = "";

    // conn_read_line fails on disconnect or a line that is too long
    while (conn_read_line(&conn, line, sizeof(line)) == 0) {

        // split the line into words (strtok_r, not strtok: it is thread safe)
        char *words[4];
        int n = 0;
        char *save;
        char *w = strtok_r(line, " ", &save);
        while (w != NULL && n < 4) {
            words[n++] = w;
            w = strtok_r(NULL, " ", &save);
        }
        if (w != NULL)
            n = 5;   // more than 4 words: wrong for every command

        int rc;
        if (n == 0) {
            rc = reply(fd, status_line(ST_BADCMD));
        }
        else if (strcmp(words[0], "QUIT") == 0) {
            if (n != 1) {
                rc = reply(fd, status_line(ST_BADCMD));
            } else {
                reply(fd, "OK bye");
                break;
            }
        }
        else if (strcmp(words[0], "SIGNUP") == 0) {
            Status st = (n == 3) ? auth_signup(words[1], words[2]) : ST_BADCMD;
            rc = reply_status(fd, st, "OK signed up");
        }
        else if (strcmp(words[0], "LOGIN") == 0) {
            Status st = (n == 3) ? auth_login(words[1], words[2]) : ST_BADCMD;
            if (st == ST_OK) {
                logged_in = 1;
                snprintf(user, sizeof(user), "%s", words[1]);
            }
            rc = reply_status(fd, st, "OK logged in");
        }
        else if (strcmp(words[0], "UPLOAD") == 0) {
            rc = handle_upload(&conn, logged_in, user, words, n);
        }
        else if (strcmp(words[0], "DOWNLOAD") == 0 ||
                 strcmp(words[0], "DELETE") == 0 ||
                 strcmp(words[0], "LIST") == 0) {
            rc = handle_file_command(fd, logged_in, user, words, n);
        }
        else {
            rc = reply(fd, status_line(ST_BADCMD));
        }

        if (rc < 0)
            break;   // client is gone
    }
}
