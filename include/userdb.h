// userdb.h -- saves users to a file so they survive a restart.
// The file is storage/users.db, one "name password" line per user.
// auth.c keeps the users in memory, this module only reads/writes the file.

#ifndef USERDB_H
#define USERDB_H

// Startup: reads the file and adds every user with auth_add().
// A missing file is fine (first run). Returns 0, or -1 on a read error.
// Also remembers path, so userdb_save() knows where to write.
int userdb_load(const char *path);

// Appends one "name password" line to the file. Returns 0 if saved, -1 on error.
// Does nothing if userdb_load() was never called (e.g. in tests).
int userdb_save(const char *user, const char *pass);

#endif
