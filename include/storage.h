#ifndef STORAGE_H
#define STORAGE_H

#include "common.h"

#include <stddef.h>

// The storage layer: files on disk in <root>/<user>/<file>, plus metadata
// in memory (each user's files, their sizes, and quota used).
// Only worker threads call these functions.


// creates the root folder.
int storage_init(const char *root);

//reads one user's folder into the metadata (called by userdb_load).
void storage_load_user(const char *user);

void storage_destroy(void);

Status storage_upload(const char *user, const char *name, const char *data, size_t len);

Status storage_download(const char *user, const char *name, char **out, size_t *out_len);

Status storage_delete(const char *user, const char *name);

Status storage_list(const char *user, char **out, size_t *out_len);

size_t storage_used(const char *user);

#endif
