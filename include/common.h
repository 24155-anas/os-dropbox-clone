// common.h -- all limits, defaults and status codes in one place.

#ifndef COMMON_H
#define COMMON_H

#include <pthread.h>
#include <stddef.h>

// user names and passwords
#define MIN_USER_LEN        3
#define MAX_USER_LEN        31
#define MAX_PASS_LEN        63
#define MAX_FNAME_LEN       63
#define MAX_USERS           256

// protocol
#define MAX_LINE    1024              // longest command line, with the '\n'
#define SESS_BUF_SIZE     4096              // read buffer of one connection

// storage
#define USER_QUOTA          (1024u * 1024u)   // 1 MB per user
#define MAX_FILE_SIZE       (256u * 1024u)    // 256 KB per file
#define STORAGE_ROOT        "storage"
#define USERS_DB            "storage/users.db"

// server defaults (can be changed with -p -c -w -q)
#define DEF_PORT            9000
#define DEF_CLIENT_THREADS  16
#define DEF_WORKER_THREADS  4
#define DEF_QUEUE_CAP       64
#define FD_REGISTRY_MAX     1024


typedef enum {
    ST_OK = 0,
    ST_EXISTS,      // ERR EXISTS    user name or file name already taken
    ST_NOTFOUND,    // ERR NOTFOUND  file does not exist
    ST_QUOTA,       // ERR QUOTA     upload would go over USER_QUOTA
    ST_SIZE,        // ERR SIZE      file is empty or bigger than MAX_FILE_SIZE
    ST_AUTH,        // ERR AUTH      wrong user name or password
    ST_NOAUTH,      // ERR NOAUTH    file command before LOGIN
    ST_BADCMD,      // ERR BADCMD    unknown command, wrong arguments, bad name
    ST_IO,          // ERR IO        error on the server side
    ST_ABORTED      // ERR SHUTDOWN  server is stopping
} Status;

const char *status_line(Status s);

//server configuration, set from command line
typedef struct {
    int port;
    int n_client_threads;
    int n_workers;
    int queue_cap;
} Config;

#endif
