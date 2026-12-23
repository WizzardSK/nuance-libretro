/* The frontend's VFS for the paths only it can open (libretro_vfs.c). */
#ifndef NUANCE_LIBRETRO_VFS_H
#define NUANCE_LIBRETRO_VFS_H
#include <stdbool.h>
#include <stddef.h>
#include "libretro.h"

/* Asks the frontend for its VFS (version 3) and, where stdio can wrap it,
 * routes the content paths with a scheme ("saf://...") through it (g_content_fopen_hook). */
#ifdef __cplusplus
extern "C"
#endif
void nuance_vfs_init(retro_environment_t environ_cb);

#endif
