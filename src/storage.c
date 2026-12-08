#include "storage.h"

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

// Temp files end with this. Clients cannot use '~' in file names,
// so a temp name can never clash with a real file.
#define TMP_SUFFIX "~tmp"

typedef struct FileEntry {
    char name[MAX_FNAME_LEN + 1];
    size_t size;
    struct FileEntry *next;
} FileEntry;

typedef struct UserMeta {
    char name[MAX_USER_LEN + 1];
    size_t used;                  // always = sum of the sizes in files
    FileEntry *files;
    struct UserMeta *next;


    //new lock for each user
    pthread_mutex_t lock;

} UserMeta;

//for task 6 better design for locks, I gave each user its own lock
//the storage-lock will only be held to find/add a user
//else each user will have his own lock in UserMeta struct, which will be held for the rest of the operation

// Locks:
//   storage_lock   protects the all_users list (finding or adding a user).
//   UserMeta.lock  protects that user's files and used. Held for the whole
//                  operation, disk I/O included.
// Lock order: take storage_lock, find the user, RELEASE storage_lock,
//   then take the user's lock. A thread never holds two locks at once,
//   so there can be no deadlock. Users are never removed while the
//   server runs, so a UserMeta pointer stays valid without storage_lock.


static pthread_mutex_t storage_lock = PTHREAD_MUTEX_INITIALIZER;
static UserMeta *all_users = NULL;
static char root_dir[256];


// metadata helpers

// Finds a user's metadata. If create is 1 and the user is missing, adds it.
static UserMeta *find_user(const char *user, int create)
{
    //hold storage lock
    pthread_mutex_lock(&storage_lock);

    for (UserMeta *u = all_users; u != NULL; u = u->next){
        if (strcmp(u->name, user) == 0){
            pthread_mutex_unlock(&storage_lock);
            return u;
        }
    }

    if (create == 0){
        pthread_mutex_unlock(&storage_lock);
        return NULL;
    }

    //else create a new user 
    UserMeta *u = calloc(1, sizeof(UserMeta));
    if (u == NULL) {
        perror("calloc");
        pthread_mutex_unlock(&storage_lock);
        return NULL;
    }
    pthread_mutex_init(&u->lock, NULL);  // initialize the user's lock as well
    snprintf(u->name, sizeof(u->name), "%s", user);
   
    //add to front
    u->next = all_users;
    all_users = u;


    //unlock at end
    pthread_mutex_unlock(&storage_lock);
    return u;
}


//called with user lock held
//....


static FileEntry *find_file(UserMeta *u, const char *name)
{
    for (FileEntry *f = u->files; f != NULL; f = f->next)
        if (strcmp(f->name, name) == 0){
            return f;
        }


    return NULL;
}

// Adds a file at the end of the list (so LIST shows upload order).
static int add_file(UserMeta *u, const char *name, size_t size)
{


    FileEntry *f = calloc(1, sizeof(FileEntry));
    if (f == NULL) {
        perror("calloc");
        return -1;
    }
    snprintf(f->name, sizeof(f->name), "%s", name);
    f->size = size;

    FileEntry **p = &u->files;
    while (*p != NULL)
        p = &(*p)->next;
    *p = f;

    return 0;
}

static void remove_file(UserMeta *u, const char *name)
{   

    FileEntry **p = &u->files;
    while (*p != NULL) {
        if (strcmp((*p)->name, name) == 0) {
            FileEntry *gone = *p;
            *p = gone->next;
            free(gone);

            return;
        }
        p = &(*p)->next;
    }


}


//disk helpers

// write() and read() may move fewer bytes than asked, so loop.
static int write_all(int fd, const char *data, size_t len)
{
    size_t done = 0;
    while (done < len) {
        ssize_t n = write(fd, data + done, len - done);
        if (n < 0) {
            if (errno == EINTR)
                continue;
            return -1;
        }
        done += n;
    }
    return 0;
}

static int read_all(int fd, char *buf, size_t len)
{
    size_t done = 0;
    while (done < len) {
        ssize_t n = read(fd, buf + done, len - done);
        if (n < 0) {
            if (errno == EINTR)
                continue;
            return -1;
        }
        if (n == 0)
            return -1;   // file is shorter than the metadata says
        done += n;
    }
    return 0;
}

// Writes data to <root>/<user>/<name> safely: first to a temp file,
// then rename(). rename is atomic, so the real name only ever holds
// a complete file. Returns ST_OK or ST_IO.
static Status write_file(const char *user, const char *name, const char *data, size_t len)
{
    char dir[512], tmp[512], final[512];
    snprintf(dir, sizeof(dir), "%s/%s", root_dir, user);
    snprintf(tmp, sizeof(tmp), "%s/%s/%s%s", root_dir, user, name, TMP_SUFFIX);
    snprintf(final, sizeof(final), "%s/%s/%s", root_dir, user, name);

    // the user's folder may not exist yet
    if (mkdir(dir, 0755) < 0 && errno != EEXIST) {
        perror("mkdir");
        return ST_IO;
    }

    int fd = open(tmp, O_WRONLY | O_CREAT | O_TRUNC, 0644);
    if (fd < 0) {
        perror("open");
        return ST_IO;
    }
    if (write_all(fd, data, len) < 0) {
        perror("write");
        close(fd);
        unlink(tmp);
        return ST_IO;
    }
    if (close(fd) < 0) {
        perror("close");
        unlink(tmp);
        return ST_IO;
    }
    if (rename(tmp, final) < 0) {
        perror("rename");
        unlink(tmp);
        return ST_IO;
    }
    return ST_OK;
}


//the four commands

Status storage_upload(const char *user, const char *name, const char *data, size_t len)
{
    if (len == 0 || len > MAX_FILE_SIZE)
        return ST_SIZE;


    UserMeta *u = find_user(user,1);
    if(u ==NULL){
        return ST_IO;
    }

    pthread_mutex_lock(&u->lock);
    
    if (find_file(u, name) != NULL) {
        pthread_mutex_unlock(&u->lock);
        return ST_EXISTS;
    }
    if (u->used + len > USER_QUOTA) {
        pthread_mutex_unlock(&u->lock);
        return ST_QUOTA;
    }

    // reserve: check and update quota together, so two uploads can never
    // both fit into the same free space
    if (add_file(u, name, len) < 0) {
        pthread_mutex_unlock(&u->lock);
        return ST_IO;
    }
    u->used += len;

    Status st = write_file(user, name, data, len);
    if (st != ST_OK) {
        // the write failed, give the reservation back
        remove_file(u, name);
        u->used -= len;
    }

    pthread_mutex_unlock(&u->lock);
    return st;
}

Status storage_download(const char *user, const char *name, char **out, size_t *out_len)
{
    *out = NULL;
    *out_len = 0;


    UserMeta *u = find_user(user, 0);
    if(u == NULL){
        return ST_NOTFOUND;
    }

    //now lock the user lock
    pthread_mutex_lock(&u->lock);

    FileEntry *f =find_file(u, name);
    if (f == NULL) {
        pthread_mutex_unlock(&u->lock);
        return ST_NOTFOUND;
    }

    char path[512];
    snprintf(path, sizeof(path), "%s/%s/%s", root_dir, user, name);

    int fd = open(path, O_RDONLY);
    if (fd < 0) {
        perror("open");
        pthread_mutex_unlock(&u->lock);
        return ST_IO;
    }

    char *buf = malloc(f->size);
    if (buf == NULL) {
        perror("malloc");
        close(fd);
        pthread_mutex_unlock(&u->lock);
        return ST_IO;
    }
    if (read_all(fd, buf, f->size) < 0) {
        perror("read");
        free(buf);
        close(fd);
        pthread_mutex_unlock(&u->lock);
        return ST_IO;
    }
    close(fd);

    *out = buf;
    *out_len = f->size;

    pthread_mutex_unlock(&u->lock);
    return ST_OK;
}

Status storage_delete(const char *user, const char *name)
{

    UserMeta *u = find_user(user, 0);
    if(u == NULL) {
        return ST_NOTFOUND;
    }

    pthread_mutex_lock(&u->lock);

    FileEntry *f = find_file(u, name);
    if (f == NULL) {
        pthread_mutex_unlock(&u->lock);
        return ST_NOTFOUND;
    }

    char path[512];
    snprintf(path, sizeof(path), "%s/%s/%s", root_dir, user, name);

    // disk first: if unlink fails, the metadata still matches the disk.
    // ENOENT means the file was already gone, so just fix the metadata.
    if (unlink(path) < 0 && errno != ENOENT) {
        perror("unlink");
        pthread_mutex_unlock(&u->lock);
        return ST_IO;
    }

    u->used -= f->size;   // give the quota back
    remove_file(u, name);

    pthread_mutex_unlock(&u->lock);
    return ST_OK;
}

Status storage_list(const char *user, char **out, size_t *out_len)
{
    *out = NULL;
    *out_len = 0;

    UserMeta *u = find_user(user, 0);
    if (u == NULL) {
        return ST_OK;
    }

    pthread_mutex_lock(&u->lock);
    if(u->files == NULL) {
        pthread_mutex_unlock(&u->lock);
        return ST_OK;   // no files: empty list
    }

    // first pass: how much space the text needs
    size_t total = 0;
    for (FileEntry *f = u->files; f != NULL; f = f->next)
        total += snprintf(NULL, 0, "%s %zu\n", f->name, f->size);

    char *text = malloc(total + 1);   // +1 for snprintf's '\0'
    if (text == NULL) {
        perror("malloc");
        pthread_mutex_unlock(&u->lock);
        return ST_IO;
    }

    // second pass: write the lines
    size_t pos = 0;
    for (FileEntry *f = u->files; f != NULL; f = f->next)
        pos += snprintf(text + pos, total + 1 - pos, "%s %zu\n", f->name, f->size);

    *out = text;
    *out_len = total;
    pthread_mutex_unlock(&u->lock);
    return ST_OK;
}

size_t storage_used(const char *user)
{

    UserMeta *u = find_user(user, 0);
    if(u == NULL) {
        return 0;
    }
    pthread_mutex_lock(&u->lock);
    size_t used = u->used;
    pthread_mutex_unlock(&u->lock);
    return used;
}


// startup and shutdown

// Ends with "~tmp"?
static int is_temp_name(const char *name)
{
    size_t n = strlen(name), s = strlen(TMP_SUFFIX);
    return n > s && strcmp(name + n - s, TMP_SUFFIX) == 0;
}

// Reads one user's folder into the metadata.
static void scan_user_dir(const char *user)
{
    char dir[512];
    snprintf(dir, sizeof(dir), "%s/%s", root_dir, user);

    DIR *d = opendir(dir);
    if (d == NULL) {
        perror("opendir");
        return;
    }

    UserMeta *u = find_user(user, 1);
    struct dirent *e;
    while (u != NULL && (e = readdir(d)) != NULL) {
        if (strcmp(e->d_name, ".") == 0 || strcmp(e->d_name, "..") == 0)
            continue;

        char path[1024];
        snprintf(path, sizeof(path), "%s/%s", dir, e->d_name);

        // half-written file from a crash: delete it
        if (is_temp_name(e->d_name)) {
            if (unlink(path) < 0)
                perror("unlink");
            continue;
        }

        struct stat sb;
        if (stat(path, &sb) < 0) {
            perror("stat");
            continue;
        }
        if (!S_ISREG(sb.st_mode))
            continue;

        if (add_file(u, e->d_name, sb.st_size) == 0)
            u->used += sb.st_size;
    }
    closedir(d);
}

int storage_init(const char *root)
{
    snprintf(root_dir, sizeof(root_dir), "%s", root);

    if (mkdir(root_dir, 0755) < 0 && errno != EEXIST) {
        perror("mkdir");
        return -1;
    }

    DIR *d = opendir(root_dir);
    if (d == NULL) {
        perror("opendir");
        return -1;
    }

    // every folder in root is one user (files like users.db are skipped)
    struct dirent *e;
    while ((e = readdir(d)) != NULL) {
        if (strcmp(e->d_name, ".") == 0 || strcmp(e->d_name, "..") == 0)
            continue;

        char path[512];
        snprintf(path, sizeof(path), "%s/%s", root_dir, e->d_name);

        struct stat sb;
        if (stat(path, &sb) == 0 && S_ISDIR(sb.st_mode))
            scan_user_dir(e->d_name);
    }
    closedir(d);
    return 0;
}

void storage_destroy(void)
{
    UserMeta *u = all_users;
    while (u != NULL) {
        FileEntry *f = u->files;
        while (f != NULL) {
            FileEntry *next_f = f->next;
            free(f);
            f = next_f;
        }
        UserMeta *next_u = u->next;
        pthread_mutex_destroy(&u->lock);
        free(u);
        u = next_u;
    }
    all_users = NULL;
}
