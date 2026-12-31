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

/*
 * @test
 * @bug 8401228
 * @summary C2: <init> may run while its holder is still being initialized via an initialized subclass
 * @requires vm.compiler2.enabled
 * @run main/othervm -Xbatch Test8401228
 */

import java.util.concurrent.CountDownLatch;
import java.util.concurrent.TimeUnit;


public class Test8401228 {
    static class X {
        static int f;
        final int v;

        X() {
            v = f;
        }

        static {
            for (int i = 0; i < 50_000; i++) {
                make(); 
            }
            pause(1000);
            started.countDown();
            try {
                done.await(3, TimeUnit.SECONDS);
            } catch (InterruptedException e) {
            }
            early = result != -1; 
            f = 42;
        }
    }

    static class Y extends X { }

    static final CountDownLatch started = new CountDownLatch(1);
    static final CountDownLatch done = new CountDownLatch(1);
    static volatile int result = -1;
    static volatile boolean early;

    static int make() {
        return new Y().v;
    }

    static void pause(int ms) {
        try {
            Thread.sleep(ms);
        } catch (InterruptedException e) {
        }
    }

    public static void main(String[] args) throws Exception {
        Thread b = new Thread(() -> {
            try {
                started.await();
            } catch (InterruptedException e) {
            }
            result = make();
            done.countDown();
        });
        b.start();

        int x = X.f;
        b.join();

        if (result != 42 || early) {
            throw new RuntimeException("B saw " + result +
                    (early ? " before X was initialized" : ""));
        }
    }
}

