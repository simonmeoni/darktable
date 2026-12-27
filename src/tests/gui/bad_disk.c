/* loaded before the C library in a test (LD_PRELOAD): a folder that cannot be
   opened, whoever asks. BAD_DIR is a part of its path. */
#define _GNU_SOURCE
#include <dirent.h>
#include <dlfcn.h>
#include <errno.h>
#include <stdlib.h>
#include <string.h>

DIR *opendir(const char *path)
{
  static DIR *(*real)(const char *);
  if(!real) real = (DIR * (*)(const char *))dlsym(RTLD_NEXT, "opendir");
  const char *bad = getenv("BAD_DIR");
  if(bad && *bad && strstr(path, bad))
  {
    errno = EACCES;
    return NULL;
  }
  return real(path);
}
