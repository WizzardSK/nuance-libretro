#pragma once
// Opening the content's files (a disc image, a zip, the files of a disc kept
// as a folder). A path with a scheme ("saf://...", as Android's storage
// access hands it over) can only be opened by the libretro frontend: the core
// sets g_content_fopen_hook to open those through its VFS (libretro_vfs.c),
// as a FILE the readers use as any other. Everything else is fopen.
#include <stdio.h>

#ifdef __cplusplus
extern "C" {
#endif

extern FILE* (*g_content_fopen_hook)(const char* path, const char* mode);

// Whether the path starts with a scheme and "://" (RFC 3986).
int content_path_has_scheme(const char* path);

FILE* content_fopen(const char* path, const char* mode);

#ifdef __cplusplus
}
#endif
