#ifndef STORAGE_H
#define STORAGE_H

#include "common.h"

#include <stddef.h>

// The storage layer: files on disk in <root>/<user>/<file>, plus metadata
// in memory (each user's files, their sizes, and quota used).
// Only worker threads call these functions.
//
// Invariant: quota used = sum of the user's file sizes, and the metadata
// matches what is on disk.

// Creates the root folder if needed and rebuilds the metadata by scanning it.
// Leftover temp files from a crash are deleted. 0 = ok, -1 = error.
int storage_init(const char *root);

// Frees all metadata. Call after the workers have stopped.
void storage_destroy(void);

// ST_OK, ST_EXISTS, ST_QUOTA, ST_SIZE or ST_IO
Status storage_upload(const char *user, const char *name, const char *data, size_t len);

// ST_OK (out = malloc'd file bytes, caller frees), ST_NOTFOUND or ST_IO
Status storage_download(const char *user, const char *name, char **out, size_t *out_len);

// ST_OK, ST_NOTFOUND or ST_IO
Status storage_delete(const char *user, const char *name);

// ST_OK. out = malloc'd text, one "<name> <size>\n" line per file,
// or NULL with out_len 0 if the user has no files.
Status storage_list(const char *user, char **out, size_t *out_len);

// Quota used by a user, in bytes (for tests).
size_t storage_used(const char *user);

#endif
