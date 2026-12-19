/*
 * Copyright (c) 2026, Alessandro Autiero. All rights reserved.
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
 */

/*
 * Some Windows kernels build the context of an exception with the stale XSAVE header found on
 * the stack. If that value passes for a compacted header that names no component, such as
 * 0x8000000000000000, the context omits the extended state and resuming from it zeroes it.
 * probe() checks for this without the JVM; fillBelowStack() plants the value for a Java caller.
 */

#include "jni.h"
#include <stdint.h>

#define FILL_QWORDS 4096 /* 32 KiB */

static volatile uint64_t sink;

#if defined(_WIN64) && defined(_M_AMD64)
#include <windows.h>
#include <malloc.h>

#define STALE_HEADER 0x8000000000000000ULL

/* CONTEXT_EX, which follows a CONTEXT with CONTEXT_XSTATE. */
typedef struct {
  LONG  Offset;
  DWORD Length;
} ContextChunk;

typedef struct {
  ContextChunk All;
  ContextChunk Legacy;
  ContextChunk XState;
} ContextLayout;

typedef struct {
  int       faulted;
  int       has_xstate;
  uintptr_t sp;
  uintptr_t area;
  DWORD     length;
  uint64_t  xcomp_bv;
} Probe;

static Probe last;

static __declspec(noinline) void fill_below_with(uint64_t value) {
  volatile uint64_t buf[FILL_QWORDS];
  int i;
  for (i = 0; i < FILL_QWORDS; i++) {
    buf[i] = value;
  }
  sink = buf[FILL_QWORDS - 1];
}

static void fill_below(void) {
  fill_below_with(STALE_HEADER);
}

static void clear_below(void) {
  fill_below_with(0);
}

static int record(EXCEPTION_POINTERS* ep) {
  CONTEXT* context = ep->ContextRecord;
  last.faulted = 1;
  last.sp = (uintptr_t)context->Rsp;
  last.has_xstate = (context->ContextFlags & CONTEXT_XSTATE) == CONTEXT_XSTATE;
  if (last.has_xstate) {
    ContextLayout* layout = (ContextLayout*)(context + 1);
    uint8_t* area = (uint8_t*)layout + layout->XState.Offset;
    last.area = (uintptr_t)area;
    last.length = layout->XState.Length;
    last.xcomp_bv = *(uint64_t*)(area + 8);
  }
  return EXCEPTION_EXECUTE_HANDLER;
}

/* Fills the stack below this frame and takes a fault. */
static __declspec(noinline) void fault(volatile uint8_t* page) {
  fill_below();
  ZeroMemory(&last, sizeof(last));
  __try {
    sink = *page;
  } __except (record(GetExceptionInformation())) {
  }
}

/* Returns 1 if the last context lacks the AVX component, 0 if not, -1 if unknown. */
static int lost_avx(void) {
  if (!last.faulted || !last.has_xstate) {
    return -1;
  }
  return (last.xcomp_bv >> 63) != 0 && (last.xcomp_bv & XSTATE_MASK_AVX) == 0 ? 1 : 0;
}

/* Calls fault() with its stack pointer moved down by 16 * k bytes, k = 0..3. */
static __declspec(noinline) void fault_at(volatile uint8_t* page, int k) {
  volatile uint8_t* pad = (volatile uint8_t*)_alloca(16 * (k + 1));
  pad[0] = 0;
  fault(page);
  sink = pad[0];
}

/*
 * Returns {status, L}: status 1 if the AVX state is lost, 0 if kept, -1 if unknown;
 * L such that the extended state is at (sp - L) & -64, or 0 if none fits.
 */
JNIEXPORT jlongArray JNICALL
Java_compiler_runtime_safepoints_ExceptionXState_probe0(JNIEnv* env, jclass cls) {
  jlong result[2] = { -1, 0 };
  jlongArray array = (*env)->NewLongArray(env, 2);
  volatile uint8_t* page;
  int i, k;
  (void)cls;
  if (array == NULL) {
    return NULL;
  }
  if ((GetEnabledXStateFeatures() & XSTATE_MASK_AVX) != 0) {
    page = (volatile uint8_t*)VirtualAlloc(NULL, 4096, MEM_RESERVE | MEM_COMMIT, PAGE_NOACCESS);
    if (page != NULL) {
      int lost = 0, kept = 0, layout = 1;
      long distance[4] = { 0, 0, 0, 0 };
      int sp_mod[4] = { 0, 0, 0, 0 };
      for (k = 0; k < 4; k++) {
        for (i = 0; i < 4; i++) {
          int r;
          fault_at(page, k);
          r = lost_avx();
          if (r == 1) lost++;
          if (r == 0) kept++;
        }
        if (!last.has_xstate || last.area >= last.sp || (last.area & 63) != 0) {
          layout = 0;
        } else {
          distance[k] = (long)(last.sp - last.area);
          sp_mod[k] = (int)(last.sp & 63);
        }
      }
      if (lost == 16) {
        result[0] = 1;
      } else if (kept == 16) {
        result[0] = 0;
      }
      if (layout) {
        long min_d = distance[0], max_d = distance[0], length;
        for (k = 1; k < 4; k++) {
          if (distance[k] < min_d) min_d = distance[k];
          if (distance[k] > max_d) max_d = distance[k];
        }
        for (length = min_d; length >= max_d - 63 && length > 0; length--) {
          int fits = 1;
          for (k = 0; k < 4; k++) {
            if (length + ((sp_mod[k] - length) & 63) != distance[k]) {
              fits = 0;
            }
          }
          if (fits) {
            result[1] = (jlong)length;
            break;
          }
        }
      }
      VirtualFree((LPVOID)(uintptr_t)page, 0, MEM_RELEASE);
      /* Do not leave the header-like value on this thread's stack. */
      clear_below();
    }
  }
  (*env)->SetLongArrayRegion(env, array, 0, 2, result);
  return array;
}

#else

JNIEXPORT jlongArray JNICALL
Java_compiler_runtime_safepoints_ExceptionXState_probe0(JNIEnv* env, jclass cls) {
  jlong result[2] = { -1, 0 };
  jlongArray array = (*env)->NewLongArray(env, 2);
  (void)cls;
  if (array != NULL) {
    (*env)->SetLongArrayRegion(env, array, 0, 2, result);
  }
  return array;
}

#endif

/* Writes 0x8000000000000000 into the 32 KiB below the stack pointer of the calling Java frame. */
JNIEXPORT void JNICALL
Java_compiler_runtime_safepoints_ExceptionXState_fillBelowStack(JNIEnv* env, jclass cls) {
  volatile uint64_t buf[FILL_QWORDS];
  int i;
  (void)env;
  (void)cls;
  for (i = 0; i < FILL_QWORDS; i++) {
    buf[i] = 0x8000000000000000ULL;
  }
  sink = buf[FILL_QWORDS - 1];
}
