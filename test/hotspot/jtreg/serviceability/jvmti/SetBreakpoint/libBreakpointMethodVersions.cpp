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

#include <atomic>
#include "jvmti.h"
#include "jvmti_common.hpp"

extern "C" {

static jvmtiEnv* jvmti = nullptr;
static std::atomic<int> events{0};

static void JNICALL
Breakpoint(jvmtiEnv* env, JNIEnv* jni, jthread thread, jmethodID method, jlocation location) {
  events++;
}

JNIEXPORT jint JNICALL
Agent_OnLoad(JavaVM* vm, char* options, void* reserved) {
  if (vm->GetEnv((void**)&jvmti, JVMTI_VERSION_1_0) != JNI_OK) {
    LOG("Agent_OnLoad: GetEnv failed");
    return JNI_ERR;
  }

  jvmtiCapabilities caps;
  memset(&caps, 0, sizeof(caps));
  caps.can_generate_breakpoint_events = 1;
  caps.can_retransform_classes = 1;
  check_jvmti_error(jvmti->AddCapabilities(&caps), "AddCapabilities");

  jvmtiEventCallbacks callbacks;
  memset(&callbacks, 0, sizeof(callbacks));
  callbacks.Breakpoint = Breakpoint;
  check_jvmti_error(jvmti->SetEventCallbacks(&callbacks, sizeof(callbacks)),
                    "SetEventCallbacks");

  check_jvmti_error(jvmti->SetEventNotificationMode(JVMTI_ENABLE,
                                                    JVMTI_EVENT_BREAKPOINT,
                                                    nullptr),
                    "SetEventNotificationMode");

  return JNI_OK;
}

JNIEXPORT void JNICALL
Java_BreakpointMethodVersions_retransform(JNIEnv* jni, jclass cls, jclass klass) {
  check_jvmti_status(jni, jvmti->RetransformClasses(1, &klass), "RetransformClasses");
}

JNIEXPORT void JNICALL
Java_BreakpointMethodVersions_setBreakpoint(JNIEnv* jni, jclass cls, jobject method, jint bci) {
  check_jvmti_status(jni, jvmti->SetBreakpoint(jni->FromReflectedMethod(method), bci), "SetBreakpoint");
}

JNIEXPORT void JNICALL
Java_BreakpointMethodVersions_clearBreakpoint(JNIEnv* jni, jclass cls, jobject method, jint bci) {
  check_jvmti_status(jni, jvmti->ClearBreakpoint(jni->FromReflectedMethod(method), bci), "ClearBreakpoint");
}

JNIEXPORT jint JNICALL
Java_BreakpointMethodVersions_breakpointEvents(JNIEnv* jni, jclass cls) {
  return events;
}

}
