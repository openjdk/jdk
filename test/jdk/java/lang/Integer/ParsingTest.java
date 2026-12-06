/*
 * Copyright (c) 2006, 2026, Oracle and/or its affiliates. All rights reserved.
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
 * @bug 5017980 6576055 8041972 8055251 8347009
 * @summary Test parsing methods
 * @run main/othervm -XX:+CompactStrings ParsingTest
 * @run main/othervm -XX:-CompactStrings ParsingTest
 */

import java.lang.IndexOutOfBoundsException;
import java.lang.NullPointerException;
import java.lang.RuntimeException;

/**
 * Tests for java.lang.Integer string and CharSequence parsing methods:
 *
 * public Integer(String s)
 * public static int parseInt(CharSequence s, int beginIndex, int endIndex, int radix)
 * public static int parseInt(String s, int radix)
 * public static int parseInt(String s)
 * public static Integer valueOf(String s)
 */

public class ParsingTest {

    public static void main(String... argv) {
        check(+100, "+100");
        check(-100, "-100");

        check(0, "+0");
        check(0, "-0");
        check(0, "+00000");
        check(0, "-00000");

        check(0, "0");
        check(1, "1");
        check(9, "9");
        check(-1, "-1");
        check(12, "12");
        check(-12, "-12");
        check(123, "123");
        check(-123, "-123");
        check(1234, "1234");
        check(1234, "+1234");
        check(-12345, "-12345");

        check(Integer.MAX_VALUE, "2147483647");
        check(Integer.MAX_VALUE, "+2147483647");
        check(Integer.MIN_VALUE, "-2147483648");
        check(Integer.MIN_VALUE + 1, "-2147483647");
        check(2147483639, "2147483639");
        check(-2147483639, "-2147483639");
        check(999999999, "999999999");
        check(999999999, "+999999999");
        check(-999999999, "-999999999");
        check(1234567890, "1234567890");
        check(-1234567890, "-1234567890");
        check(0, "0000000000");
        check(0, "+0000000000");
        check(0, "-0000000000");
        check(1, "00000000001");
        check(1, "+00000000001");
        check(-1, "-00000000001");
        check(123, "\u0661\u0662\u0663");
        check(-123, "-\u0661\u0662\u0663");
        check(123, "\uff11\uff12\uff13");

        checkFailure(null);
        checkFailure("");
        checkFailure("\u0000");
        checkFailure("\u002f");
        checkFailure(":");
        checkFailure(":1");
        checkFailure("a");
        checkFailure("a1");
        checkFailure("\u007f");
        checkFailure("\u0080");
        checkFailure("\u00b2");
        checkFailure("\u00ff");
        checkFailure("+");
        checkFailure("-");
        checkFailure("++");
        checkFailure("+-");
        checkFailure("-+");
        checkFailure("--");
        checkFailure("++100");
        checkFailure("--100");
        checkFailure("+-6");
        checkFailure("-+6");
        checkFailure("*100");
        checkFailure("2147483648");
        checkFailure("+2147483648");
        checkFailure("-2147483649");
        checkFailure("2147483650");
        checkFailure("-2147483650");
        checkFailure("9999999999");
        checkFailure("-9999999999");
        checkFailure("21474836470");
        checkFailure("0214748369900");
        checkFailure("1/");
        checkFailure("1:");
        checkFailure("1\u00b2");
        checkFailure("1a");
        checkFailure("1/2");
        checkFailure("1:2");
        checkFailure("1\u00b22");
        checkFailure("1a2");
        checkFailure("12/");
        checkFailure("12:");
        checkFailure("12\u00b2");
        checkFailure("12a");
        checkFailure("123a");
        checkFailure("12a4");
        checkFailure("1234/");
        checkFailure("1234:");
        checkFailure("123456789/");
        checkFailure("123456789:");
        checkFailure("-123456789:");
        checkFailure("123456789a");
        checkFailure("-123456789a");
        checkFailure("12345678a0");
        checkFailure("-12345678a0");
        checkFailure("214748364/");
        checkFailure("214748364:");
        checkFailure("214748364\u00b2");
        checkFailure("12\u0100");
        checkFailure("\u0661a");
        checkFailure("1\uD83D\uDE00");

        checkRadix(5, "101", 2);
        checkRadix(-63, "-77", 8);
        checkRadix(Integer.MAX_VALUE, "7fffffff", 16);
        checkRadix(Integer.MIN_VALUE, "-80000000", 16);
        checkRadix(35, "z", 36);

        checkRadixFailure(null, 16, "Cannot parse null string");
        checkRadixFailure(null, Character.MIN_RADIX - 1, "Cannot parse null string");
        checkRadixFailure("10", Character.MIN_RADIX - 1, "radix 1 less than Character.MIN_RADIX");
        checkRadixFailure("10", Character.MAX_RADIX + 1, "radix 37 greater than Character.MAX_RADIX");
        checkRadixFailure("10", Integer.MIN_VALUE, "radix -2147483648 less than Character.MIN_RADIX");
        checkRadixFailure("10", Integer.MAX_VALUE, "radix 2147483647 greater than Character.MAX_RADIX");
        checkRadixFailure("", 16, "For input string: \"\" under radix 16");
        checkRadixFailure("80000000", 16, "For input string: \"80000000\" under radix 16");
        checkRadixFailure("1g", 16, "For input string: \"1g\" under radix 16");

        // check offset based methods
        check(0, "+00000", 0, 6, 10);
        check(0, "-00000", 0, 6, 10);
        check(0, "test-00000", 4, 10, 10);
        check(-12345, "test-12345", 4, 10, 10);
        check(12345, "xx12345yy", 2, 7, 10);
        check(15, "xxFyy", 2, 3, 16);

        checkNumberFormatException("", 0, 0, 10);
        checkNumberFormatException("+-6", 0, 3, 10);
        checkNumberFormatException("1000000", 7, 7, 10);
        checkNumberFormatException("1000000", 0, 2, Character.MAX_RADIX + 1);
        checkNumberFormatException("1000000", 0, 2, Character.MIN_RADIX - 1);

        checkIndexOutOfBoundsException("1000000", 10, 4, 10);
        checkIndexOutOfBoundsException("1000000", -1, 2, Character.MAX_RADIX + 1);
        checkIndexOutOfBoundsException("1000000", -1, 2, Character.MIN_RADIX - 1);
        checkIndexOutOfBoundsException("1000000", 10, 2, Character.MAX_RADIX + 1);
        checkIndexOutOfBoundsException("1000000", 10, 2, Character.MIN_RADIX - 1);
        checkIndexOutOfBoundsException("-1", 0, 3, 10);
        checkIndexOutOfBoundsException("-1", 2, 3, 10);
        checkIndexOutOfBoundsException("-1", -1, 2, 10);

        checkNull(0, 1, 10);
        checkNull(-1, 0, 10);
        checkNull(0, 0, 10);
        checkNull(0, -1, 10);
        checkNull(-1, -1, -1);
    }

    @SuppressWarnings("deprecation")
    private static void check(int expected, String val) {
        int n = Integer.parseInt(val);
        if (n != expected)
            throw new RuntimeException("Integer.parseInt failed. String:" +
                                                val + " Result:" + n);
        n = Integer.parseInt(val, 10);
        if (n != expected)
            throw new RuntimeException("Integer.parseInt(String, 10) failed. String:" +
                                                val + " Result:" + n);
        n = Integer.valueOf(val);
        if (n != expected)
            throw new RuntimeException("Integer.valueOf(String) failed. String:" +
                                                val + " Result:" + n);
        n = new Integer(val);
        if (n != expected)
            throw new RuntimeException("new Integer(String) failed. String:" +
                                                val + " Result:" + n);
    }

    @SuppressWarnings("deprecation")
    private static void checkFailure(String val) {
        String expectedMessage = (val == null)
                ? "Cannot parse null string"
                : "For input string: \"" + val + "\"";
        int n = 0;
        try {
            n = Integer.parseInt(val);
            System.err.println("parseInt(" + val + ") incorrectly returned " + n);
            throw new RuntimeException();
        } catch (NumberFormatException nfe) {
            if (!expectedMessage.equals(nfe.getMessage())) {
                throw new RuntimeException("Unexpected message for parseInt(" + val + "): " + nfe.getMessage());
            }
        }
        try {
            n = Integer.parseInt(val, 10);
            System.err.println("parseInt(" + val + ", 10) incorrectly returned " + n);
            throw new RuntimeException();
        } catch (NumberFormatException nfe) {
            if (!expectedMessage.equals(nfe.getMessage())) {
                throw new RuntimeException("Unexpected message for parseInt(" + val + ", 10): " + nfe.getMessage());
            }
        }
        try {
            n = Integer.valueOf(val);
            System.err.println("valueOf(" + val + ") incorrectly returned " + n);
            throw new RuntimeException();
        } catch (NumberFormatException nfe) {
            if (!expectedMessage.equals(nfe.getMessage())) {
                throw new RuntimeException("Unexpected message for valueOf(" + val + "): " + nfe.getMessage());
            }
        }
        try {
            n = new Integer(val);
            System.err.println("new Integer(" + val + ") incorrectly returned " + n);
            throw new RuntimeException();
        } catch (NumberFormatException nfe) {
            if (!expectedMessage.equals(nfe.getMessage())) {
                throw new RuntimeException("Unexpected message for new Integer(" + val + "): " + nfe.getMessage());
            }
        }
    }

    private static void checkRadix(int expected, String val, int radix) {
        int n = Integer.parseInt(val, radix);
        if (n != expected) {
            throw new RuntimeException("Integer.parseInt(String, " + radix + ") failed. String:" +
                                                val + " Result:" + n);
        }
    }

    private static void checkRadixFailure(String val, int radix, String expectedMessage) {
        try {
            int n = Integer.parseInt(val, radix);
            System.err.println("parseInt(" + val + ", " + radix + ") incorrectly returned " + n);
            throw new RuntimeException();
        } catch (NumberFormatException nfe) {
            if (!expectedMessage.equals(nfe.getMessage())) {
                throw new RuntimeException("Unexpected message for parseInt(" + val + ", " + radix + "): "
                        + nfe.getMessage());
            }
        }
    }

    private static void checkNumberFormatException(String val, int start, int end, int radix) {
        int n = 0;
        try {
            n = Integer.parseInt(val, start, end, radix);
            System.err.println("parseInt(" + val + ", " + start + ", " + end + ", " + radix +
                    ") incorrectly returned " + n);
            throw new RuntimeException();
        } catch (NumberFormatException nfe) {
            ; // Expected
        }
    }

    private static void checkIndexOutOfBoundsException(String val, int start, int end, int radix) {
        int n = 0;
        try {
            n = Integer.parseInt(val, start, end, radix);
            System.err.println("parseInt(" + val + ", " + start + ", " + end + ", " + radix  +
                    ") incorrectly returned " + n);
            throw new RuntimeException();
        } catch (IndexOutOfBoundsException ioob) {
            ; // Expected
        }
    }

    private static void checkNull(int start, int end, int radix) {
        int n = 0;
        try {
            n = Integer.parseInt(null, start, end, radix);
            System.err.println("parseInt(null, " + start + ", " + end + ", " + radix +
                    ") incorrectly returned " + n);
            throw new RuntimeException();
        } catch (NullPointerException npe) {
            ; // Expected
        }
    }

    private static void check(int expected, String val, int start, int end, int radix) {
        int n = Integer.parseInt(val, start, end, radix);
        if (n != expected)
            throw new RuntimeException("Integer.parsedInt failed. Expected: " + expected + " String: \"" +
                    val + "\", start: " + start + ", end: " + end + ", radix: " + radix + " Result:" + n);
    }
}
