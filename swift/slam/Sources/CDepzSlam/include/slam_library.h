/* SPDX-License-Identifier: Apache-2.0 */
/* libdepz_slam, loaded at run time, so that a program with this package starts without it.
 * On iPhone and iPad it is linked: an app holds it as a framework. */
#pragma once

#include <depz/slam.h>

#include "slam_functions.g.h"

/* Every function of slam.h, under its own name. */
#define DEPZ_SLAM_FIELD(name) __typeof__(name) *name;
typedef struct {
  DEPZ_SLAM_FUNCTIONS(DEPZ_SLAM_FIELD)
} depz_slam_library;
#undef DEPZ_SLAM_FIELD

/* The library's functions (loaded once), or NULL, with the loader's words in *cause. Looked for beside the
 * SDK's libdepz, in DEPZ_LIB_DIR and where the system looks (an rpath, LD_LIBRARY_PATH). From any thread. */
const depz_slam_library *depz_slam_library_load(const char **cause);

/* The library's file name on this system. */
const char *depz_slam_library_file(void);
