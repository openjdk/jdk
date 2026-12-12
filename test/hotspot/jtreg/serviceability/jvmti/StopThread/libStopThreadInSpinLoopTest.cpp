/*
 * Copyright (c) 2026, Loongson Technology Co. Ltd. All rights reserved.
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

extern "C" {

static jvmtiEnv* g_jvmti = nullptr;

JNIEXPORT jint JNICALL
Agent_OnLoad(JavaVM* vm, char* options, void* reserved) {
  (void)options;
  (void)reserved;
  jint res = vm->GetEnv(reinterpret_cast<void**>(&g_jvmti), JVMTI_VERSION_1_2);
  if (res != JNI_OK || g_jvmti == nullptr) {
    fprintf(stderr, "Agent_OnLoad: GetEnv failed: %d\n", (int)res);
    return JNI_ERR;
  }

  jvmtiCapabilities caps;
  memset(&caps, 0, sizeof(caps));
  caps.can_signal_thread = 1;
  jvmtiError err = g_jvmti->AddCapabilities(&caps);
  if (err != JVMTI_ERROR_NONE) {
    fprintf(stderr, "Agent_OnLoad: AddCapabilities failed: %d\n", (int)err);
    return JNI_ERR;
  }
  return JNI_OK;
}

JNIEXPORT jint JNICALL
Java_StopThreadInSpinLoopTest_stopThread(JNIEnv* env, jclass cls, jthread thread, jobject exception) {
  (void)env;
  (void)cls;
  if (g_jvmti == nullptr) {
    return (jint)JVMTI_ERROR_INTERNAL;
  }
  return (jint)g_jvmti->StopThread(thread, exception);
}

} // extern "C"
