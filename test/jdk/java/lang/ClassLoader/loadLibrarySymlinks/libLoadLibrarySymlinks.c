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

#include "jni.h"

static jint current_jni_version = JNI_VERSION_21;

JNIEXPORT jint JNICALL
JNI_OnLoad(JavaVM *vm, void *reserved) {
    JNIEnv *env;
    jclass cl;
    jmethodID mid;

    if ((*vm)->GetEnv(vm, (void**) &env, current_jni_version) != JNI_OK) {
        return JNI_EVERSION; /* JNI version not supported */
    }
    cl = (*env)->FindClass(env, "LoadLibrarySymlinksTest");
    if (cl == NULL) {
        return JNI_ERR;
    }
    mid = (*env)->GetStaticMethodID(env, cl, "nativeLibraryLoaded", "()V");
    if (mid == NULL) {
        return JNI_ERR;
    }
    (*env)->CallStaticVoidMethod(env, cl, mid);
    if ((*env)->ExceptionCheck(env)) {
        (*env)->ExceptionDescribe(env);
        (*env)->FatalError(env, "Exception thrown");
    }
    return current_jni_version;
}
