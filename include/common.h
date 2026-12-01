/*
 * common.h -- every tunable constant and every status code in the server.
 *
 * ASSUMPTIONS (also stated in README.md and the report):
 *   - One user may hold at most USER_QUOTA bytes in total.
 *   - One file may be at most MAX_FILE_SIZE bytes; files are held whole in
 *     memory while in transit, which is why that limit exists.
 *   - File names are flat: no directories, no '/', no "..".
 *   - Passwords are stored as received (the manual permits this) and are
 *     NEVER written to a log.
 */
#ifndef COMMON_H
#define COMMON_H

#include <pthread.h>
#include <stddef.h>


/* ---- identity limits ---------------------------------------------------- */
#define MIN_USER_LEN        3
#define MAX_USER_LEN        31
#define MAX_PASS_LEN        63
#define MAX_FNAME_LEN       63

/* ---- protocol limits ---------------------------------------------------- */
#define MAX_LINE            1024            /* longest command line incl. \n  */
#define SESS_BUF_SIZE       4096            /* per-session read buffer        */

/* ---- storage limits ----------------------------------------------------- */
#define USER_QUOTA          (1024u * 1024u) /* 1 MB per user                  */
#define MAX_FILE_SIZE       (256u * 1024u)  /* 256 KB per file                */
#define STORAGE_ROOT        "storage"
#define USERS_DB            "storage/users.db"

/* ---- server defaults (overridable on the command line) ------------------ */
#define DEF_PORT            9000
#define DEF_CLIENT_THREADS  16
#define DEF_WORKER_THREADS  4
#define DEF_QUEUE_CAP       64
#define FD_REGISTRY_MAX     1024            /* max concurrent live sessions   */

/* ---- status codes ------------------------------------------------------- */
/*
 * One code per distinct protocol outcome. status_line() maps a code to the
 * text that goes on the wire. ST_OK maps to the bare "OK" because the suffix
 * ("uploaded", "deleted", ...) depends on the command; the client thread
 * appends it. Nothing else in the program writes a reply string literal.
 */
typedef enum {
    ST_OK = 0,
    ST_EXISTS,      /* ERR EXISTS    signup user taken, or upload name taken  */
    ST_NOTFOUND,    /* ERR NOTFOUND  download/delete of a file we do not have */
    ST_QUOTA,       /* ERR QUOTA     would push the user over USER_QUOTA      */
    ST_SIZE,        /* ERR SIZE      file larger than MAX_FILE_SIZE, or 0     */
    ST_AUTH,        /* ERR AUTH      bad user/password on LOGIN               */
    ST_NOAUTH,      /* ERR NOAUTH    file command issued before LOGIN         */
    ST_BADCMD,      /* ERR BADCMD    unknown verb, bad arity, bad name        */
    ST_IO,          /* ERR IO        the server failed, not the client        */
    ST_ABORTED      /* ERR SHUTDOWN  task discarded because we are closing    */
} Status;

/* Wire text for a status, without the trailing newline. Never NULL. */
const char *status_line(Status s);

/* Runtime configuration, filled by parse_args() in main.c. */
typedef struct {
    int port;
    int n_client_threads;
    int n_workers;
    int queue_cap;
} Config;




//USERS MANAGEMENT
#define MAX_USERS 256


#endif /* COMMON_H */
