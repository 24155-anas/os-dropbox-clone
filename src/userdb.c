#include "userdb.h"
#include "auth.h"
#include "common.h"
#include "storage.h"

#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

static const char *db_path = NULL;

int userdb_load(const char *path)
{
    db_path = path;

    FILE *f = fopen(path, "r");
    if (f == NULL) {
        if (errno == ENOENT) {
            return 0;   // no file yet: first run, no users
        }
        perror(path);
        return -1;
    }

    // each line is "name password": add the user, then load their files
    int loaded = 0;
    char name[MAX_USER_LEN + 1];
    char pass[MAX_PASS_LEN + 1];
    while (fscanf(f, "%31s %63s", name, pass) == 2) {
        auth_add(name, pass);

        // also load the user's file in meta data
        storage_load_user(name);
        
        loaded++;
    }

    fclose(f);
    fprintf(stderr, "loaded %d users\n", loaded);   // never print passwords
    return 0;
}

int userdb_save(const char *user, const char *pass)
{
    if (db_path == NULL) {
        return 0;   // no file in use (e.g. in tests)
    }

    // O_APPEND: always write at the end, old users are never overwritten
    int fd = open(db_path, O_WRONLY | O_APPEND | O_CREAT, 0600);
    if (fd < 0) {
        perror(db_path);
        return -1;
    }

    char line[MAX_USER_LEN + MAX_PASS_LEN + 3];   // name + ' ' + pass + '\n' + '\0'
    int len = snprintf(line, sizeof(line), "%s %s\n", user, pass);

    // write the whole line in one call
    if (write(fd, line, len) != len) {
        perror("write users.db");
        close(fd);
        return -1;
    }

    if (close(fd) < 0) {
        perror("close users.db");
        return -1;
    }
    return 0;
}
