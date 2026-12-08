#ifndef AUTH_H
#define AUTH_H
#include "common.h"

// SIGNUP: ST_OK, ST_EXISTS (name taken), ST_BADCMD (bad name/password),
// ST_IO (table full, or could not save to users.db)
// The user is saved to users.db before it is added.
Status auth_signup(const char *user, const char *pass);

// Startup only (used by userdb_load): adds a user without writing the file.
// Same results as auth_signup.
Status auth_add(const char *user, const char *pass);

// LOGIN: ST_OK or ST_AUTH
Status auth_login(const char *user, const char *pass);

#endif
