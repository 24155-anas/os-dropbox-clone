#ifndef AUTH_H
#define AUTH_H
#include "common.h"


Status auth_signup(const char *user, const char *pass);

Status auth_add(const char *user, const char *pass);

Status auth_login(const char *user, const char *pass);

#endif
