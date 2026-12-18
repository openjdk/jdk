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
 * @summary verify MotifDnDConstants#getTargetListTable
 * @key headful
 * @requires (os.family == "linux")
 * @modules java.base/jdk.internal.misc
 *          java.desktop/sun.awt.X11:+open
 */

import java.awt.Toolkit;
import java.lang.reflect.Method;
import java.nio.ByteBuffer;
import java.nio.ByteOrder;
import java.util.Arrays;

import jdk.internal.misc.Unsafe;
import sun.awt.X11.XAtom;
import sun.awt.X11.XConstants;
import sun.awt.X11.XToolkit;

public class MotifTargetListTable {
    private static final Unsafe UNSAFE = Unsafe.getUnsafe();
    private static long display;
    private static long window;
    private static long atom;
    private static Method parser;

    public static void main(String[] args) throws Exception {
        Toolkit.getDefaultToolkit();
        XToolkit.awtLock();
        try {
            init();

            checkOrder(ByteOrder.LITTLE_ENDIAN);
            checkOrder(ByteOrder.BIG_ENDIAN);
            check("unsupported property format",
                    header(ByteOrder.nativeOrder(), 16, 0), 16, null);
        } finally {
            try {
                destroyWindow();
            } finally {
                XToolkit.awtUnlock();
            }
        }
    }

    private static void init() throws Exception{
        Class<?> constants = Class.forName("sun.awt.X11.MotifDnDConstants");
        parser = constants.getDeclaredMethod("getTargetListTable", long.class);
        parser.setAccessible(true);

        display = XToolkit.getDisplay();
        long screen = (long) xlib("DefaultScreen", display);
        long root = (long) xlib("RootWindow", display, screen);

        window = (long) xlib("XCreateWindow",
                display, root,
                // x, y, width, height, border_width, depth
                0, 0, 1, 1, 0, 0,
                // class, visual, valuemask, attributes
                XConstants.InputOnly, 0L, 0L, 0L);

        if (window == 0) {
            throw new RuntimeException("Cannot create window");
        }

        Method getAtom = XAtom.class.getDeclaredMethod("getAtom");
        getAtom.setAccessible(true);
        atom = (long) getAtom.invoke(XAtom.get("_MOTIF_DRAG_TARGETS"));
    }

    private static void destroyWindow() throws Exception {
        if (window != 0) {
            xlib("XDestroyWindow", display, window);
        }
    }

    private static ByteBuffer header(ByteOrder order, int size, int lists) {
        return ByteBuffer
                .allocate(size)
                .order(order)
                .put((byte) (order == ByteOrder.LITTLE_ENDIAN ? 'l' : 'B'))
                .put((byte) 0)
                .putShort((short) lists)
                .putInt(size);
    }

    private static void checkOrder(ByteOrder order) throws Exception {
        check(order + " empty table", header(order, 8, 0), 8, new long[0][]);

        // check that target values are read in the byte order specified by the header
        ByteBuffer table = header(order, 8 + 2 + 2 * 4, 1);
        table.putShort((short) 2).putInt(0x01020304).putInt(0x11223344);
        check(order + " two targets", table, 8, new long[][] {{0x01020304, 0x11223344}});

        // check that target and list counts are read as unsigned
        int count = 0x8000;
        long[] targets = new long[count];
        ByteBuffer large = header(order, 8 + 2 + 4 * count, 1);
        large.putShort((short) count);
        for (int i = 0; i < count; i++) {
            targets[i] = i + 1;
            large.putInt(i + 1);
        }
        check(order + " unsigned target count", large, 8, new long[][] {targets});

        ByteBuffer many = header(order, 8 + 2 * count, count);
        long[][] lists = new long[count][];
        Arrays.fill(lists, new long[0]);
        check(order + " unsigned list count", many, 8, lists);

        // check truncated data handling
        check(order + " short header", header(order, 8, 0).limit(7), 8, null);
        ByteBuffer shortCount = header(order, 16, 2);
        shortCount.putShort((short) 1).putInt(42).putShort((short) 0);
        check(order + " short second count", shortCount.limit(15), 8, null);
        check(order + " short last target", table.limit(17), 8, null);
    }

    private static void check(String description, ByteBuffer data, int format,
                              long[][] expected) throws Exception {
        int length = data.limit();
        long address = UNSAFE.allocateMemory(length);
        try {
            for (int i = 0; i < length; i++) {
                UNSAFE.putByte(address + i, data.get(i));
            }
            xlib("XChangeProperty", display, window, atom, atom, format, 0,
                    address, length / (format / 8));
        } finally {
            UNSAFE.freeMemory(address);
        }
        long[][] actual = (long[][]) parser.invoke(null, window);
        if (!Arrays.deepEquals(expected, actual)) {
            throw new RuntimeException(description + ": unexpected target list table");
        }
    }

    private static Object xlib(String name, Object... args) throws Exception {
        Class<?> wrapper = Class.forName("sun.awt.X11.XlibWrapper");
        for (Method method : wrapper.getDeclaredMethods()) {
            if (method.getName().equals(name)) {
                method.setAccessible(true);
                return method.invoke(null, args);
            }
        }
        throw new RuntimeException(name);
    }
}
