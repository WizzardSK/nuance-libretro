#include "content_file.h"

#include <cstring>

extern "C" {

FILE* (*g_content_fopen_hook)(const char* path, const char* mode) = nullptr;

int content_path_has_scheme(const char* path)
{
  const auto alpha = [](char c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z'); };
  if (!path || !alpha(*path))
    return 0;
  const char* p = path + 1;
  while (alpha(*p) || (*p >= '0' && *p <= '9') || *p == '+' || *p == '-' || *p == '.')
    ++p;
  return std::strncmp(p, "://", 3) == 0;
}

FILE* content_fopen(const char* path, const char* mode)
{
  if (g_content_fopen_hook && content_path_has_scheme(path))
    return g_content_fopen_hook(path, mode);
#if defined(__GLIBC__)
  return fopen64(path, mode);
#else
  return fopen(path, mode);
#endif
}

}
