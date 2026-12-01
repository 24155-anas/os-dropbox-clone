
#ifndef AUTH_H
#define AUTH_H
#include "common.h"
#include <stdbool.h>




// SIGNUP: ST_OK, ST_EXISTS (name taken), ST_BADCMD (bad name/password), ST_IO (table full)
Status auth_signup(const char *user, const char *pass);

// LOGIN: ST_OK or ST_AUTH
Status auth_login(const char *user, const char *pass);

#endif