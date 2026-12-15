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

/**
 * @test
 * @bug 8392784 8399619
 * @enablePreview
 * @run main/othervm -Xbatch -XX:CompileCommand=compileonly,${test.main.class}::test* ${test.main.class}
 * @run main ${test.main.class}
 */

public class TestInfinitePushValueTypesDown {

    static value class MyValue1 {
        Object other;

        MyValue1(Object other) {
            this.other = other;
        }
    }
    
    static value class MyValue2 {
        MyValue2 other;

        MyValue2(MyValue2 other) {
            this.other = other;
        }
    }

    static Object test1() {
        Object other = null;
        for (int i = 0; i < 1; i++) {
            other = new MyValue1(other);
        }
        return other;
    }

    static MyValue2 test2() {
        MyValue2 v = null;
        for (int j = 0; j < 10; j++) {
            v = new MyValue2(v);
        }
        return v;
    }
    
    
    public static void main(String[] args) {
        for (int i = 0; i < 50_000; i++) {
            test1();
            test2();
        }
    }
}

