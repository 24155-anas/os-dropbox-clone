#ifndef STORAGE_H
#define STORAGE_H

#include "common.h"

#include <stddef.h>

// The storage layer: files on disk in <root>/<user>/<file>, plus metadata
// in memory (each user's files, their sizes, and quota used).
// Only worker threads call these functions.


int storage_init(const char *root);
void storage_destroy(void);

Status storage_upload(const char *user, const char *name, const char *data, size_t len);

Status storage_download(const char *user, const char *name, char **out, size_t *out_len);

Status storage_delete(const char *user, const char *name);

Status storage_list(const char *user, char **out, size_t *out_len);

size_t storage_used(const char *user);

#endif
