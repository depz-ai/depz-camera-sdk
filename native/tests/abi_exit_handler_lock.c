/* SPDX-License-Identifier: Apache-2.0 */
/* Windows: the C runtime holds a lock while exit handlers run, and a static object made for the first time needs it. An
 * exit handler that waits for one of the library's threads (depz_pipeline_stop) hung when that thread was at OpenCV's
 * first look at its threads: depz_context_create does that now. Here the handler waits for a thread that does OpenCV's
 * first parallel work, which hung every time without that. */
#include <windows.h>

#include <stdio.h>
#include <stdlib.h>

#include <depz/depz.h>

#include "common/image_ops.h"

static const depz_internal_image_ops_t *ops;

static DWORD WINAPI work(LPVOID unused) {
  static uint8_t src[1024 * 1024 * 3], dst[700 * 700 * 3]; /* large enough to be shared out among threads */
  (void)unused;
  return ops->resize_linear_u8c3(src, 1024, 1024, 1024 * 3, dst, 700, 700, 700 * 3) == DEPZ_OK ? 0 : 1;
}

static void at_exit(void) {
  DWORD code = 1;
  HANDLE thread = CreateThread(NULL, 0, work, NULL, 0, NULL);
  if (thread == NULL || WaitForSingleObject(thread, 20000) != WAIT_OBJECT_0) {
    puts("FAIL: the thread waits for the exit handler");
    fflush(stdout);
    TerminateProcess(GetCurrentProcess(), 1);
  }
  if (!GetExitCodeThread(thread, &code) || code != 0) {
    puts("FAIL: the work");
    fflush(stdout);
    TerminateProcess(GetCurrentProcess(), 1);
  }
  puts("PASS: the thread ended during the exit");
}

int main(void) {
  depz_context *ctx = NULL;
  if (atexit(at_exit) != 0) return 2;
  if (depz_context_create(NULL, &ctx) != DEPZ_OK) return 2;
  ops = depz_internal_image_ops(DEPZ_INTERNAL_IMAGE_OPS_ABI);
  return ops == NULL ? 2 : 0;
}
