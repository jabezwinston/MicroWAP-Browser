/*
 * MicroWAP Browser — simulator persistence (stdio)
 *
 * Backs the host's store hooks (wap_host_t load / save) with a directory
 * and its bookmark hooks with a "URL title" text file.  NULL / "" turns
 * either off.
 */
#ifndef WAP_STORE_POSIX_H
#define WAP_STORE_POSIX_H

#ifdef __cplusplus
extern "C" {
#endif

void store_posix_set_dir(const char *dir);
void store_posix_set_bookmarks(const char *path);
#include "wap.h"
void store_posix_hooks(wap_host_t *host);

#ifdef __cplusplus
}
#endif

#endif /* WAP_STORE_POSIX_H */
