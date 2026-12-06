// Tests for src/storage.c
// Build and run: make storage_test && ./storage_test
// Uses its own folder "test_storage", never the server's "storage".

#include "storage.h"

#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#define ROOT "test_storage"

int failures = 0;

void check(int ok, const char *msg)
{
    if (!ok) {
        printf("  FAIL: %s\n", msg);
        failures++;
    }
}

// 1 if the file exists on disk
int on_disk(const char *user, const char *name)
{
    char path[256];
    struct stat sb;
    sprintf(path, "%s/%s/%s", ROOT, user, name);
    return stat(path, &sb) == 0;
}

// sum of the sizes shown by LIST; must always equal storage_used()
size_t list_total(const char *user)
{
    char *text;
    size_t len, total = 0;
    storage_list(user, &text, &len);
    if (text == NULL)
        return 0;

    char *line = text;
    while (line < text + len) {
        char name[64];
        size_t size;
        sscanf(line, "%63s %zu", name, &size);
        total += size;
        line = strchr(line, '\n') + 1;
    }
    free(text);
    return total;
}

// ---------- test 1: upload, then download gives back the same bytes ----------
void test_upload_download(void)
{
    printf("test 1: upload and download\n");

    char data[1000];
    for (int i = 0; i < 1000; i++)
        data[i] = (char)(i * 7);   // includes '\0' and non-text bytes

    check(storage_upload("alice", "a.bin", data, 1000) == ST_OK, "upload failed");
    check(on_disk("alice", "a.bin"), "file not on disk");
    check(!on_disk("alice", "a.bin~tmp"), "temp file left behind");

    char *got;
    size_t len;
    check(storage_download("alice", "a.bin", &got, &len) == ST_OK, "download failed");
    check(len == 1000, "downloaded size is wrong");
    check(got != NULL && memcmp(got, data, 1000) == 0, "downloaded bytes differ");
    free(got);

    check(storage_used("alice") == 1000, "quota used should be 1000");
}

// ---------- test 2: errors ----------
void test_errors(void)
{
    printf("test 2: EXISTS, NOTFOUND, SIZE\n");
    char *got;
    size_t len;

    check(storage_upload("alice", "a.bin", "xyz", 3) == ST_EXISTS, "duplicate name allowed");
    check(storage_used("alice") == 1000, "failed upload changed the quota");

    check(storage_download("alice", "nope", &got, &len) == ST_NOTFOUND, "download of missing file");
    check(storage_download("nobody", "a.bin", &got, &len) == ST_NOTFOUND, "download for unknown user");
    check(storage_delete("alice", "nope") == ST_NOTFOUND, "delete of missing file");

    check(storage_upload("alice", "empty", "", 0) == ST_SIZE, "empty file allowed");
    char *big = calloc(1, MAX_FILE_SIZE + 1);
    check(storage_upload("alice", "big", big, MAX_FILE_SIZE + 1) == ST_SIZE, "too big file allowed");
    free(big);
}

// ---------- test 3: delete gives the quota back ----------
void test_delete(void)
{
    printf("test 3: delete\n");

    check(storage_delete("alice", "a.bin") == ST_OK, "delete failed");
    check(!on_disk("alice", "a.bin"), "file still on disk");
    check(storage_used("alice") == 0, "quota not given back");

    char *got;
    size_t len;
    check(storage_download("alice", "a.bin", &got, &len) == ST_NOTFOUND, "deleted file downloadable");
    check(storage_upload("alice", "a.bin", "new", 3) == ST_OK, "cannot reuse name after delete");
    storage_delete("alice", "a.bin");
}

// ---------- test 4: list ----------
void test_list(void)
{
    printf("test 4: list\n");
    char *text;
    size_t len;

    check(storage_list("carol", &text, &len) == ST_OK, "list failed");
    check(text == NULL && len == 0, "new user should have an empty list");

    storage_upload("carol", "one.txt", "abc", 3);
    storage_upload("carol", "two.txt", "hello", 5);

    storage_list("carol", &text, &len);
    const char *expected = "one.txt 3\ntwo.txt 5\n";
    check(text != NULL && len == strlen(expected) && memcmp(text, expected, len) == 0,
          "list text is wrong");
    free(text);

    // users are separate
    char *got;
    check(storage_download("bob", "one.txt", &got, &len) == ST_NOTFOUND, "bob sees carol's file");
}

// ---------- test 5: quota limit ----------
void test_quota(void)
{
    printf("test 5: quota of %u bytes\n", USER_QUOTA);
    char *chunk = calloc(1, MAX_FILE_SIZE);

    // 4 x 256 KB = exactly 1 MB: all must fit
    check(storage_upload("dave", "f1", chunk, MAX_FILE_SIZE) == ST_OK, "upload 1 failed");
    check(storage_upload("dave", "f2", chunk, MAX_FILE_SIZE) == ST_OK, "upload 2 failed");
    check(storage_upload("dave", "f3", chunk, MAX_FILE_SIZE) == ST_OK, "upload 3 failed");
    check(storage_upload("dave", "f4", chunk, MAX_FILE_SIZE) == ST_OK, "upload 4 failed");
    check(storage_used("dave") == USER_QUOTA, "quota should be exactly full");

    // one more byte does not fit
    check(storage_upload("dave", "f5", "x", 1) == ST_QUOTA, "upload over quota allowed");
    check(!on_disk("dave", "f5"), "rejected file is on disk");

    // after a delete there is room again
    storage_delete("dave", "f1");
    check(storage_upload("dave", "f5", "x", 1) == ST_OK, "no room after delete");
    check(storage_used("dave") == list_total("dave"), "quota != sum of file sizes");

    free(chunk);
}

// ---------- test 6: quota race, many uploads of one user at once ----------
#define RACERS 8
#define RACE_SIZE (200 * 1024)     // 5 fit into 1 MB, 6 do not
Status race_result[RACERS];
char race_data[RACE_SIZE];

void *race_upload(void *arg)
{
    long id = (long)arg;
    char name[32];
    sprintf(name, "race%ld", id);
    race_result[id] = storage_upload("erin", name, race_data, RACE_SIZE);
    return NULL;
}

void test_quota_race(void)
{
    printf("test 6: %d uploads of 200 KB at once, only 5 fit\n", RACERS);
    pthread_t t[RACERS];

    for (long i = 0; i < RACERS; i++)
        pthread_create(&t[i], NULL, race_upload, (void *)i);
    for (int i = 0; i < RACERS; i++)
        pthread_join(t[i], NULL);

    int ok = 0, quota = 0;
    for (int i = 0; i < RACERS; i++) {
        if (race_result[i] == ST_OK) ok++;
        if (race_result[i] == ST_QUOTA) quota++;
    }
    printf("  OK: %d  QUOTA: %d\n", ok, quota);
    check(ok == 5, "exactly 5 uploads should succeed");
    check(quota == RACERS - 5, "the rest should get QUOTA");
    check(storage_used("erin") == 5 * RACE_SIZE, "quota used is wrong");
    check(storage_used("erin") <= USER_QUOTA, "user is over quota");
    check(list_total("erin") == storage_used("erin"), "quota != sum of file sizes");
}

// ---------- test 7: different users at once ----------
#define USERS 10

void *user_work(void *arg)
{
    long id = (long)arg;
    char user[32];
    sprintf(user, "user%ld", id);
    for (int i = 0; i < 5; i++) {
        char name[32];
        sprintf(name, "file%d", i);
        storage_upload(user, name, "data", 4);
    }
    storage_delete(user, "file0");
    return NULL;
}

void test_many_users(void)
{
    printf("test 7: %d users working at once\n", USERS);
    pthread_t t[USERS];

    for (long i = 0; i < USERS; i++)
        pthread_create(&t[i], NULL, user_work, (void *)i);
    for (int i = 0; i < USERS; i++)
        pthread_join(t[i], NULL);

    for (int i = 0; i < USERS; i++) {
        char user[32];
        sprintf(user, "user%d", i);
        check(storage_used(user) == 16, "each user should have 4 files of 4 bytes");
        check(list_total(user) == storage_used(user), "quota != sum of file sizes");
    }
}

// ---------- test 8: restart rebuilds the metadata from disk ----------
void test_restart(void)
{
    printf("test 8: restart\n");
    size_t carol_before = storage_used("carol");
    size_t erin_before = storage_used("erin");

    // a half-written file, as if the server crashed during an upload
    FILE *f = fopen(ROOT "/carol/crash.txt~tmp", "w");
    fputs("half", f);
    fclose(f);

    storage_destroy();
    check(storage_init(ROOT) == 0, "init after restart failed");

    check(storage_used("carol") == carol_before, "carol's quota changed after restart");
    check(storage_used("erin") == erin_before, "erin's quota changed after restart");
    check(!on_disk("carol", "crash.txt~tmp"), "leftover temp file not removed");

    char *got;
    size_t len;
    check(storage_download("carol", "two.txt", &got, &len) == ST_OK, "file lost after restart");
    check(len == 5 && memcmp(got, "hello", 5) == 0, "file content changed after restart");
    free(got);
}

int main(void)
{
    setvbuf(stdout, NULL, _IOLBF, 0);

    system("rm -rf " ROOT);   // start from an empty folder
    if (storage_init(ROOT) < 0) {
        printf("storage_init failed\n");
        return 1;
    }

    test_upload_download();
    test_errors();
    test_delete();
    test_list();
    test_quota();
    test_quota_race();
    test_many_users();
    test_restart();

    storage_destroy();
    system("rm -rf " ROOT);

    if (failures == 0) {
        printf("ALL TESTS PASSED\n");
        return 0;
    }
    printf("%d TESTS FAILED\n", failures);
    return 1;
}
