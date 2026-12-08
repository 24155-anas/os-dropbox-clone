// userdb.h  saves users to a file so they survive a restart.
// auth.c keeps the users in memory, this module only reads/writes the file.

#ifndef USERDB_H
#define USERDB_H

//used on startup to load the users from the file into memory
int userdb_load(const char *path);
int userdb_save(const char *user, const char *pass);

#endif
