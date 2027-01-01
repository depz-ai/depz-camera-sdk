/* SPDX-License-Identifier: Apache-2.0 */
#ifndef _GNU_SOURCE
#define _GNU_SOURCE /* dladdr */
#endif
#include "slam_library.h"

#include <dlfcn.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#ifdef __APPLE__
#include <TargetConditionals.h>
#endif

#if defined(__APPLE__) && TARGET_OS_IPHONE
/* iPhone and iPad: a framework of the app, which is linked. The system loads it with the app. */
#define FILE_NAME "depz_slam.framework"
#elif defined(__APPLE__)
#define FILE_NAME "libdepz_slam.0.dylib"
#define SYSTEM_NAME "@rpath/" FILE_NAME
#else
#define FILE_NAME "libdepz_slam.so.0"
#define SYSTEM_NAME FILE_NAME
#endif

static pthread_once_t once = PTHREAD_ONCE_INIT;
static depz_slam_library library;
static int loaded;
static char why[1024];

#if defined(__APPLE__) && TARGET_OS_IPHONE
static void load(void) {
#define TAKE(name) library.name = name;
  DEPZ_SLAM_FUNCTIONS(TAKE)
#undef TAKE
  loaded = 1;
}
#else

static void *open_in(const char *folder, size_t length) {
  char path[4096];
  int n = snprintf(path, sizeof path, "%.*s/%s", (int)length, folder, FILE_NAME);
  if (n < 0 || (size_t)n >= sizeof path || access(path, R_OK) != 0) return NULL;
  void *l = dlopen(path, RTLD_NOW);
  if (!l) snprintf(why, sizeof why, "%s", dlerror());
  return l;
}

static void load(void) {
  void *l = NULL;
  Dl_info sdk;
  if (dladdr((const void *)&depz_version, &sdk) && sdk.dli_fname) {
    const char *end = strrchr(sdk.dli_fname, '/');
    if (end) l = open_in(sdk.dli_fname, (size_t)(end - sdk.dli_fname));
  }
  const char *folder = getenv("DEPZ_LIB_DIR");
  if (!l && folder && *folder) l = open_in(folder, strlen(folder));
  if (!l) {
    l = dlopen(SYSTEM_NAME, RTLD_NOW);
    if (!l && !*why) snprintf(why, sizeof why, "%s", dlerror());
  }
  if (!l) return;
#define TAKE(name)                                                                              \
  library.name = (__typeof__(name) *)dlsym(l, #name);                                           \
  if (!library.name) {                                                                          \
    snprintf(why, sizeof why, "%s has no %s: it is of another version", FILE_NAME, #name);      \
    return;                                                                                     \
  }
  DEPZ_SLAM_FUNCTIONS(TAKE)
#undef TAKE
  loaded = 1;
}
#endif

const depz_slam_library *depz_slam_library_load(const char **cause) {
  pthread_once(&once, load);
  if (cause) *cause = why;
  return loaded ? &library : NULL;
}

const char *depz_slam_library_file(void) { return FILE_NAME; }
