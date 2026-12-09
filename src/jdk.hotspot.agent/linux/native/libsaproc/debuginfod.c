/*
 * Copyright (c) 2026, Oracle and/or its affiliates. All rights reserved.
 * Copyright (c) 2026, NTT DATA.
 * DO NOT ALTER OR REMOVE COPYRIGHT NOTICES OR THIS FILE HEADER.
 *
 * This code is free software; you can redistribute it and/or modify it
 * under the terms of the GNU General Public License version 2 only, as
 * published by the Free Software Foundation.
 *
 * This code is distributed in the hope that it will be useful, but WITHOUT
 * ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or
 * FITNESS FOR A PARTICULAR PURPOSE.  See the GNU General Public License
 * version 2 for more details (a copy is included in the LICENSE file that
 * accompanied this code).
 *
 * You should have received a copy of the GNU General Public License version
 * 2 along with this work; if not, write to the Free Software Foundation,
 * Inc., 51 Franklin St, Fifth Floor, Boston, MA 02110-1301 USA.
 *
 * Please contact Oracle, 500 Oracle Parkway, Redwood Shores, CA 94065 USA
 * or visit www.oracle.com if you need additional information or have any
 * questions.
 *
 */
#include <errno.h>
#include <dlfcn.h>
#include <libgen.h>
#include <stdio.h>
#include <stdlib.h>

#include "debuginfod.h"
#include "libproc_impl.h"

#define LIBDEBUGINFOD "libdebuginfod.so.1"

// from /usr/include/elfutils/debuginfod.h

typedef struct debuginfod_client debuginfod_client;

typedef debuginfod_client* (*debuginfod_begin_t)(void);
static debuginfod_begin_t debuginfod_begin;

typedef int (*debuginfod_find_debuginfo_t)(debuginfod_client *client,
                                         const unsigned char *build_id,
                                         int build_id_len,
                                         char **path);
static debuginfod_find_debuginfo_t debuginfod_find_debuginfo;

typedef int (*debuginfod_progressfn_t)(debuginfod_client *c, long a, long b);
typedef void (*debuginfod_set_progressfn_t)(debuginfod_client *c,
                                          debuginfod_progressfn_t fn);
static debuginfod_set_progressfn_t debuginfod_set_progressfn;

typedef void (*debuginfod_set_user_data_t)(debuginfod_client *client, void *value);
static debuginfod_set_user_data_t debuginfod_set_user_data;

typedef void* (*debuginfod_get_user_data_t)(debuginfod_client *client);
static debuginfod_get_user_data_t debuginfod_get_user_data;

typedef void (*debuginfod_end_t)(debuginfod_client *client);
static debuginfod_end_t debuginfod_end;


struct progress_data {
  char *filename;
  int message_shown;
};

static int initialized = 0;


static int download_progress(debuginfod_client *c, long a, long b) {
  struct progress_data *data = (struct progress_data *)debuginfod_get_user_data(c);
  printf("\rDownloading debuginfo of %s ... %ld bytes", data->filename, a);
  fflush(stdout);
  data->message_shown = 1;
  return 0;
}

#define LOOKUP_FUNC(lib, fn)                                          \
  fn = (fn##_t)dlsym(lib, #fn);                                       \
  if (fn == NULL) {                                                   \
    print_error("Could not lookup " #fn " from " LIBDEBUGINFOD "\n"); \
    return 0;                                                         \
  }

int debuginfod_client_init() {
  if (!initialized && getenv("SA_DEBUGINFOD_ENABLED") != NULL) {
    void *lib = dlopen(LIBDEBUGINFOD, RTLD_LAZY);
    if (lib == NULL) {
      print_warning("Could not load " LIBDEBUGINFOD "\n");
    } else {
      LOOKUP_FUNC(lib, debuginfod_begin)
      LOOKUP_FUNC(lib, debuginfod_find_debuginfo)
      LOOKUP_FUNC(lib, debuginfod_set_progressfn)
      LOOKUP_FUNC(lib, debuginfod_set_user_data)
      LOOKUP_FUNC(lib, debuginfod_get_user_data)
      LOOKUP_FUNC(lib, debuginfod_end)

      initialized = 1;
    }
  }

  return initialized;
}

int download_and_open_debuginfo(const char *elffilename, const unsigned char *build_id, size_t build_id_len) {
  debuginfod_client *client = debuginfod_begin();
  if (client == NULL) {
    print_error("debuginfod_begin() failed (errno = %d)\n", errno);
    return -1;
  }

  struct progress_data data = {
    .filename = basename((char*)elffilename),
    .message_shown = 0
  };
  debuginfod_set_user_data(client, &data);
  debuginfod_set_progressfn(client, &download_progress);

  int debug_fd = debuginfod_find_debuginfo(client, build_id, build_id_len, NULL);
  if (data.message_shown) {
    printf("\n"); // put new line from the progress information
  }
  if (debug_fd < 0) {
    print_error("debuginfod_find_debuginfo() failed (%s: errno = %d)\n", elffilename, debug_fd);
  }

  debuginfod_end(client);

  return debug_fd;
}
