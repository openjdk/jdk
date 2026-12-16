/*
 * Copyright (c) 2026, Oracle and/or its affiliates. All rights reserved.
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

#include <jni.h>
#include <jvmti.h>
#include <stdio.h>
#include <string.h>
#include "jvmti_common.hpp"

// set by Agent_OnLoad
static jvmtiEnv* jvmti = nullptr;

extern "C" {

JNIEXPORT void JNICALL
Java_NotifyFramePopHeapTest_notifyFramePop(JNIEnv* jni, jclass klass, jthread thread) {
  jmethodID foo = jni->GetStaticMethodID(klass, "foo", "(I)V");
  if (foo == nullptr) {
    jni->FatalError("GetStaticMethodID: foo method not found");
  }

  jvmtiError err = jvmti->SuspendThread(thread);
  check_jvmti_status(jni, err, "notifyFramePop: error in JVMTI SuspendThread");

  jvmtiFrameInfo frames[64];
  jint count;
  err = jvmti->GetStackTrace(thread, 0, 64, frames, &count);
  check_jvmti_status(jni, err, "notifyFramePop: error in JVMTI GetStackTrace");
  for (int depth = count - 1; depth >= 0; depth--) {
    if (frames[depth].method == foo) {
      err = jvmti->NotifyFramePop(thread, depth);
      check_jvmti_status(jni, err, "notifyFramePop: error in JVMTI NotifyFramePop");

      err = jvmti->ResumeThread(thread);
      check_jvmti_status(jni, err, "notifyFramePop: error in JVMTI ResumeThread");
      return;
    }
  }
  jni->FatalError("foo frame not found");
}

JNIEXPORT jint JNICALL
Agent_OnLoad(JavaVM* jvm, char* options, void* reserved) {
  jvmtiCapabilities caps;
  jvmtiError err;

  printf("Agent_OnLoad: started\n");
  if (jvm->GetEnv((void **) (&jvmti), JVMTI_VERSION) != JNI_OK) {
    LOG("Agent_OnLoad: error in GetEnv");
    return JNI_ERR;
  }

  memset(&caps, 0, sizeof(caps));
  caps.can_suspend = caps.can_generate_frame_pop_events = 1;
  caps.can_support_virtual_threads = 1;
  err = jvmti->AddCapabilities(&caps);
  if (err != JVMTI_ERROR_NONE) {
    LOG("Agent_OnLoad: error in JVMTI AddCapabilities: %d\n", err);
    return JNI_ERR;
  }

  printf("Agent_OnLoad: finished\n");

  return 0;
}

} // extern "C"
