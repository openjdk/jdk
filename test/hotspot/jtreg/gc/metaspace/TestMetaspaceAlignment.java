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

package gc.metaspace;

import java.io.ByteArrayOutputStream;
import java.io.DataOutputStream;
import java.lang.management.ManagementFactory;

/*
 * @test TestMetaspaceAlignment
 * @bug 8396918
 * @requires vm.flagless
 * @summary Test that aligned and unaligned MaxMetaspaceSize can be set correctly.
 * @library /test/lib
 * @modules java.base/jdk.internal.misc
 *          java.management
 *
 * @comment For JDK25 -XX:MaxMetaspaceSize=32768K (32M) works for the aligned
 *          value and -XX:MaxMetaspaceSize=32772K (32M + 4K) fails for the
 *          unaligned value. Release bits "works" for the unaligned value with
 *          extra metaspace full GCs. Fastdebug bits fails an assertion for
 *          the unaligned value.
 * @comment For JDK28, -XX:MaxMetaspaceSize=49152K (48M) is the aligned value
 *          and -XX:MaxMetaspaceSize=49156K (48M + 4K) is the unaligned value.
 *
 * @run main/othervm -Xms256M -Xmx256M -XX:+UseSerialGC
 *   -XX:MetaspaceSize=8M -XX:MaxMetaspaceSize=49152K
 *   -Xlog:gc*,gc+metaspace=trace,metaspace=info
 *   gc.metaspace.TestMetaspaceAlignment
 *
 * @run main/othervm -Xms256M -Xmx256M -XX:+UseSerialGC
 *   -XX:MetaspaceSize=8M -XX:MaxMetaspaceSize=49156K
 *   -Xlog:gc*,gc+metaspace=trace,metaspace=info
 *   gc.metaspace.TestMetaspaceAlignment
 */

public class TestMetaspaceAlignment extends ClassLoader {
    public static void main(String[] args) throws Exception {
        var loader = new TestMetaspaceAlignment();
        // Define enough classes to force expansion of the metaspace, so we hit the high-watermark check.
        for (int i = 0; i < 35000; i++) {
            var buffer = new ByteArrayOutputStream();
            var out = new DataOutputStream(buffer);
            out.writeInt(0xCAFEBABE);
            out.writeShort(0); out.writeShort(52);
            out.writeShort(5);
            out.writeByte(1); out.writeUTF("Generated" + i);
            out.writeByte(7); out.writeShort(1);
            out.writeByte(1); out.writeUTF("java/lang/Object");
            out.writeByte(7); out.writeShort(3);
            out.writeShort(0x21); out.writeShort(2); out.writeShort(4);
            out.writeShort(0); out.writeShort(0); out.writeShort(0); out.writeShort(0);
            byte[] bytes = buffer.toByteArray();
            loader.defineClass(null, bytes, 0, bytes.length);
        }
        System.out.println("Defined 35000 classes");
        for (var pool : ManagementFactory.getMemoryPoolMXBeans()) {
            if (pool.getName().contains("Metaspace") || pool.getName().contains("Class Space"))
                System.out.println(pool.getName() + ": " + pool.getUsage());
        }
        java.lang.ref.Reference.reachabilityFence(loader);
    }
}
