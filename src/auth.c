
#include "auth.h"
#include "userdb.h"
#include <ctype.h>     // isalnum
#include <pthread.h>   // pthread_mutex_*
#include <stdbool.h>   // bool
#include <string.h>    // strlen, strcmp




typedef struct {
    char username[MAX_USER_LEN + 1];
    char password[MAX_PASS_LEN + 1];
} User;

//globals for user management
static User users[MAX_USERS];
static int num_users = 0;
static pthread_mutex_t users_mutex = PTHREAD_MUTEX_INITIALIZER;




// Adds a user to the array in memory. save = 1 also writes it to users.db first.
static Status add_user(const char *user, const char *pass, int save) {
    
    if(strlen(user) < MIN_USER_LEN || strlen(user) > MAX_USER_LEN) {
        return ST_BADCMD; // Invalid username or password length
    }
   

    for(size_t i = 0; i < strlen(user); i++) {
        // cast: isalnum() needs a value 0..255, but char can be negative
        if(!isalnum((unsigned char)user[i])) {
            return ST_BADCMD;
        }
    }

    //checking password
    if(strlen(pass) < 1 || strlen(pass) > MAX_PASS_LEN) {
        return ST_BADCMD;
    }


    //take lock
    pthread_mutex_lock(&users_mutex);
    //check if username exists
    bool user_exists = false;
    for(int i = 0; i < num_users; i++) {
        if (strcmp(users[i].username, user) == 0) {
            user_exists = true;
            break;
        }
    }

    if(user_exists) {
        pthread_mutex_unlock(&users_mutex);
        return ST_EXISTS;
    }

    if(num_users >= MAX_USERS) {
        pthread_mutex_unlock(&users_mutex);
        return ST_IO;
    }

    //save to the file first
    if(save && userdb_save(user, pass) < 0) {
        pthread_mutex_unlock(&users_mutex);
        return ST_IO;
    }

    //adding new user
    strcpy(users[num_users].username, user);
    strcpy(users[num_users].password, pass);

    num_users++;
    pthread_mutex_unlock(&users_mutex);
    return ST_OK;
    
}

Status auth_signup(const char *user, const char *pass) {

    //for signup, naya user ha so write in usersdb file as well
    return add_user(user, pass, 1);
}

Status auth_add(const char *user, const char *pass) {
    return add_user(user, pass, 0);
}

Status auth_login(const char *user, const char *pass) {
    
    pthread_mutex_lock(&users_mutex);
    for(int i = 0; i < num_users; i++) {
        if (strcmp(users[i].username, user) == 0) {
            if(strcmp(users[i].password, pass) == 0) {
                pthread_mutex_unlock(&users_mutex);
                return ST_OK; // Successful login
            } else {
                pthread_mutex_unlock(&users_mutex);
                return ST_AUTH; // Incorrect password
            }
        }
    }
    pthread_mutex_unlock(&users_mutex);
    return ST_AUTH; // User not found   
}