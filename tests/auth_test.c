// Tests for src/auth.c
// Build and run: make auth_test && ./auth_test

#include "auth.h"

#include <pthread.h>
#include <stdio.h>
#include <string.h>

int failures = 0;

void check(int ok, const char *msg)
{
    if (!ok) {
        printf("  FAIL: %s\n", msg);
        failures++;
    }
}

int users_added = 0;   // successful signups so far (needed by test 6)

// ---------- test 1: bad names and passwords are rejected ----------
void test_bad_input(void)
{
    printf("test 1: bad names and passwords\n");

    check(auth_signup("ab", "pw") == ST_BADCMD, "2-char name accepted");
    check(auth_signup("", "pw") == ST_BADCMD, "empty name accepted");
    check(auth_signup("bad name", "pw") == ST_BADCMD, "name with space accepted");
    check(auth_signup("bob!", "pw") == ST_BADCMD, "name with ! accepted");
    check(auth_signup("../x", "pw") == ST_BADCMD, "name with ../ accepted");
    check(auth_signup("abcdefghijabcdefghijabcdefghijab", "pw") == ST_BADCMD,
          "32-char name accepted");
    check(auth_signup("goodname", "") == ST_BADCMD, "empty password accepted");

    char long_pass[100];
    memset(long_pass, 'p', 64);    // 64 chars, limit is 63
    long_pass[64] = '\0';
    check(auth_signup("goodname", long_pass) == ST_BADCMD, "64-char password accepted");

    check(auth_login("goodname", "") == ST_AUTH, "rejected user was stored");
}

// ---------- test 2: names and passwords exactly at the limits ----------
void test_limits(void)
{
    printf("test 2: names and passwords at the limits\n");

    check(auth_signup("abc", "p") == ST_OK, "3-char name rejected");
    check(auth_signup("abcdefghijabcdefghijabcdefghija", "pw") == ST_OK,
          "31-char name rejected");

    char max_pass[100];
    memset(max_pass, 'p', 63);
    max_pass[63] = '\0';
    check(auth_signup("maxpass", max_pass) == ST_OK, "63-char password rejected");
    check(auth_login("maxpass", max_pass) == ST_OK, "63-char password cannot log in");

    users_added += 3;
}

// ---------- test 3: normal signup and login ----------
void test_signup_login(void)
{
    printf("test 3: signup and login\n");

    check(auth_signup("alice", "pw1") == ST_OK, "signup failed");
    check(auth_signup("alice", "other") == ST_EXISTS, "same name signed up twice");
    check(auth_signup("Alice", "pw1") == ST_OK, "names should be case sensitive");
    users_added += 2;

    check(auth_login("alice", "pw1") == ST_OK, "correct login refused");
    check(auth_login("alice", "pw1") == ST_OK, "second login of same user refused");
    check(auth_login("alice", "wrong") == ST_AUTH, "wrong password accepted");
    check(auth_login("alice", "pw") == ST_AUTH, "part of the password accepted");
    check(auth_login("nobody", "pw1") == ST_AUTH, "unknown user accepted");
    check(auth_login("", "") == ST_AUTH, "empty login accepted");
}

// ---------- test 4: many threads sign up the SAME name ----------
#define SAME 20
Status same_result[SAME];

void *signup_bob(void *arg)
{
    long id = (long)arg;
    same_result[id] = auth_signup("bob", "pw");
    return NULL;
}

void test_same_name_race(void)
{
    printf("test 4: %d threads sign up \"bob\" at once\n", SAME);
    pthread_t t[SAME];

    for (long i = 0; i < SAME; i++)
        pthread_create(&t[i], NULL, signup_bob, (void *)i);
    for (int i = 0; i < SAME; i++)
        pthread_join(t[i], NULL);

    int ok = 0, exists = 0;
    for (int i = 0; i < SAME; i++) {
        if (same_result[i] == ST_OK) ok++;
        if (same_result[i] == ST_EXISTS) exists++;
    }
    printf("  OK: %d  EXISTS: %d\n", ok, exists);
    check(ok == 1, "bob was signed up more than once");
    check(exists == SAME - 1, "the others did not get EXISTS");
    users_added += ok;
}

// ---------- test 5: many threads sign up DIFFERENT names ----------
#define DIFF 50
Status diff_result[DIFF];

void *signup_unique(void *arg)
{
    long id = (long)arg;
    char name[32];
    sprintf(name, "user%ld", id);
    diff_result[id] = auth_signup(name, "secret");
    auth_login("alice", "pw1");    // a login running next to the signups
    return NULL;
}

void test_different_names(void)
{
    printf("test 5: %d threads sign up different names at once\n", DIFF);
    pthread_t t[DIFF];

    for (long i = 0; i < DIFF; i++)
        pthread_create(&t[i], NULL, signup_unique, (void *)i);
    for (int i = 0; i < DIFF; i++)
        pthread_join(t[i], NULL);

    int ok = 0;
    for (int i = 0; i < DIFF; i++)
        if (diff_result[i] == ST_OK) ok++;
    check(ok == DIFF, "some signups failed");
    users_added += ok;

    // everyone who signed up must be able to log in
    int logins = 0;
    for (int i = 0; i < DIFF; i++) {
        char name[32];
        sprintf(name, "user%d", i);
        if (auth_login(name, "secret") == ST_OK) logins++;
    }
    check(logins == DIFF, "a signed-up user cannot log in");
}

// ---------- test 6: the table gets full (must run last) ----------
void test_table_full(void)
{
    printf("test 6: table full after %d users\n", MAX_USERS);

    int i = 0;
    while (users_added < MAX_USERS) {
        char name[32];
        sprintf(name, "fill%d", i++);
        if (auth_signup(name, "pw") != ST_OK) {
            check(0, "signup failed before the table was full");
            return;
        }
        users_added++;
    }

    check(auth_signup("onemore", "pw") == ST_IO, "signup allowed past MAX_USERS");
    check(auth_login("alice", "pw1") == ST_OK, "old user cannot log in after table filled");
}

int main(void)
{
    setvbuf(stdout, NULL, _IOLBF, 0);

    test_bad_input();
    test_limits();
    test_signup_login();
    test_same_name_race();
    test_different_names();
    test_table_full();

    if (failures == 0) {
        printf("ALL TESTS PASSED\n");
        return 0;
    }
    printf("%d TESTS FAILED\n", failures);
    return 1;
}
