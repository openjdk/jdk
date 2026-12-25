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

/**
 * Tests for java.lang.Long string and CharSequence parsing methods:
 *
 * public Long(String s)
 * public static long parseLong(CharSequence s, int beginIndex, int endIndex, int radix)
 * public static long parseLong(String s, int radix)
 * public static long parseLong(String s)
 * public static Long valueOf(String s)
 */

public class ParsingTest {

    public static void main(String... argv) {
        check(+100L, "+100");
        check(-100L, "-100");

        check(0L, "+0");
        check(0L, "-0");
        check(0L, "+00000");
        check(0L, "-00000");

        check(0L, "0");
        check(1L, "1");
        check(9L, "9");
        check(-1L, "-1");
        check(12L, "12");
        check(-12L, "-12");
        check(123L, "123");
        check(-123L, "-123");
        check(1234L, "1234");
        check(1234L, "+1234");
        check(-12345L, "-12345");
        check(12345678901234567L, "12345678901234567");

        check(Long.MAX_VALUE, "9223372036854775807");
        check(Long.MAX_VALUE, "+9223372036854775807");
        check(Long.MIN_VALUE, "-9223372036854775808");
        check(Long.MIN_VALUE + 1, "-9223372036854775807");
        check(9223372036854775799L, "9223372036854775799");
        check(-9223372036854775799L, "-9223372036854775799");
        check(999999999999999999L, "999999999999999999");
        check(999999999999999999L, "+999999999999999999");
        check(-999999999999999999L, "-999999999999999999");
        check(1234567890123456789L, "1234567890123456789");
        check(-1234567890123456789L, "-1234567890123456789");
        check(0L, "0000000000000000000");
        check(0L, "+0000000000000000000");
        check(0L, "-0000000000000000000");
        check(1L, "00000000000000000001");
        check(1L, "+00000000000000000001");
        check(-1L, "-00000000000000000001");
        check(123L, "\u0661\u0662\u0663");
        check(-123L, "-\u0661\u0662\u0663");
        check(123L, "\uff11\uff12\uff13");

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
        checkFailure("9223372036854775808");
        checkFailure("+9223372036854775808");
        checkFailure("-9223372036854775809");
        checkFailure("9223372036854775810");
        checkFailure("-9223372036854775810");
        checkFailure("9999999999999999999");
        checkFailure("-9999999999999999999");
        checkFailure("92233720368547758070");
        checkFailure("0922337203685477589900");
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
        checkFailure("123456789012345678/");
        checkFailure("123456789012345678:");
        checkFailure("-123456789012345678:");
        checkFailure("123456789012345678a");
        checkFailure("-123456789012345678a");
        checkFailure("12345678901234567a0");
        checkFailure("-12345678901234567a0");
        checkFailure("922337203685477580/");
        checkFailure("922337203685477580:");
        checkFailure("922337203685477580\u00b2");
        checkFailure("12\u0100");
        checkFailure("\u0661a");
        checkFailure("1\uD83D\uDE00");

        checkRadix(5L, "101", 2);
        checkRadix(-63L, "-77", 8);
        checkRadix(Long.MAX_VALUE, "7fffffffffffffff", 16);
        checkRadix(Long.MIN_VALUE, "-8000000000000000", 16);
        checkRadix(35L, "z", 36);

        checkRadixFailure(null, 16, "Cannot parse null string");
        checkRadixFailure(null, Character.MIN_RADIX - 1, "Cannot parse null string");
        checkRadixFailure("10", Character.MIN_RADIX - 1, "radix 1 less than Character.MIN_RADIX");
        checkRadixFailure("10", Character.MAX_RADIX + 1, "radix 37 greater than Character.MAX_RADIX");
        checkRadixFailure("10", Integer.MIN_VALUE, "radix -2147483648 less than Character.MIN_RADIX");
        checkRadixFailure("10", Integer.MAX_VALUE, "radix 2147483647 greater than Character.MAX_RADIX");
        checkRadixFailure("", 16, "For input string: \"\" under radix 16");
        checkRadixFailure("8000000000000000", 16, "For input string: \"8000000000000000\" under radix 16");
        checkRadixFailure("1g", 16, "For input string: \"1g\" under radix 16");

        check(0L, "test-00000", 4, 10, 10);
        check(-12345L, "test-12345", 4, 10, 10);
        check(12345L, "xx12345yy", 2, 7, 10);
        check(123456789012345L, "xx123456789012345yy", 2, 17, 10);
        check(15L, "xxFyy", 2, 3, 16);

        checkNumberFormatException("", 0, 0, 10);
        checkNumberFormatException("+-6", 0, 3, 10);
        checkNumberFormatException("1000000", 7, 7, 10);
        checkNumberFormatException("1000000", 0, 2, Character.MAX_RADIX + 1);
        checkNumberFormatException("1000000", 0, 2, Character.MIN_RADIX - 1);

        checkIndexOutOfBoundsException("", 1, 1, 10);
        checkIndexOutOfBoundsException("1000000", 10, 4, 10);
        checkIndexOutOfBoundsException("1000000", 10, 2, Character.MAX_RADIX + 1);
        checkIndexOutOfBoundsException("1000000", 10, 2, Character.MIN_RADIX - 1);
        checkIndexOutOfBoundsException("1000000", -1, 2, Character.MAX_RADIX + 1);
        checkIndexOutOfBoundsException("1000000", -1, 2, Character.MIN_RADIX - 1);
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
    private static void check(long expected, String val) {
        long n = Long.parseLong(val);
        if (n != expected)
            throw new RuntimeException("Long.parseLong failed. String:" +
                                       val + " Result:" + n);
        n = Long.parseLong(val, 10);
        if (n != expected)
            throw new RuntimeException("Long.parseLong(String, 10) failed. String:" +
                                       val + " Result:" + n);
        n = Long.valueOf(val);
        if (n != expected)
            throw new RuntimeException("Long.valueOf(String) failed. String:" +
                                       val + " Result:" + n);
        n = new Long(val);
        if (n != expected)
            throw new RuntimeException("new Long(String) failed. String:" +
                                       val + " Result:" + n);
    }

    @SuppressWarnings("deprecation")
    private static void checkFailure(String val) {
        String expectedMessage = (val == null)
                ? "Cannot parse null string"
                : "For input string: \"" + val + "\"";
        long n = 0L;
        try {
            n = Long.parseLong(val);
            System.err.println("parseLong(" + val + ") incorrectly returned " + n);
            throw new RuntimeException();
        } catch (NumberFormatException nfe) {
            if (!expectedMessage.equals(nfe.getMessage())) {
                throw new RuntimeException("Unexpected message for parseLong(" + val + "): " + nfe.getMessage());
            }
        }
        try {
            n = Long.parseLong(val, 10);
            System.err.println("parseLong(" + val + ", 10) incorrectly returned " + n);
            throw new RuntimeException();
        } catch (NumberFormatException nfe) {
            if (!expectedMessage.equals(nfe.getMessage())) {
                throw new RuntimeException("Unexpected message for parseLong(" + val + ", 10): " + nfe.getMessage());
            }
        }
        try {
            n = Long.valueOf(val);
            System.err.println("valueOf(" + val + ") incorrectly returned " + n);
            throw new RuntimeException();
        } catch (NumberFormatException nfe) {
            if (!expectedMessage.equals(nfe.getMessage())) {
                throw new RuntimeException("Unexpected message for valueOf(" + val + "): " + nfe.getMessage());
            }
        }
        try {
            n = new Long(val);
            System.err.println("new Long(" + val + ") incorrectly returned " + n);
            throw new RuntimeException();
        } catch (NumberFormatException nfe) {
            if (!expectedMessage.equals(nfe.getMessage())) {
                throw new RuntimeException("Unexpected message for new Long(" + val + "): " + nfe.getMessage());
            }
        }
    }

    private static void checkRadix(long expected, String val, int radix) {
        long n = Long.parseLong(val, radix);
        if (n != expected) {
            throw new RuntimeException("Long.parseLong(String, " + radix + ") failed. String:" +
                                       val + " Result:" + n);
        }
    }

    private static void checkRadixFailure(String val, int radix, String expectedMessage) {
        try {
            long n = Long.parseLong(val, radix);
            System.err.println("parseLong(" + val + ", " + radix + ") incorrectly returned " + n);
            throw new RuntimeException();
        } catch (NumberFormatException nfe) {
            if (!expectedMessage.equals(nfe.getMessage())) {
                throw new RuntimeException("Unexpected message for parseLong(" + val + ", " + radix + "): "
                        + nfe.getMessage());
            }
        }
    }

    private static void checkNumberFormatException(String val, int start, int end, int radix) {
        long n = 0;
        try {
            n = Long.parseLong(val, start, end, radix);
            System.err.println("parseLong(" + val + ", " + start + ", " + end + ", " + radix +
                    ") incorrectly returned " + n);
            throw new RuntimeException();
        } catch (NumberFormatException nfe) {
            ; // Expected
        }
    }

    private static void checkIndexOutOfBoundsException(String val, int start, int end, int radix) {
        long n = 0;
        try {
            n = Long.parseLong(val, start, end, radix);
            System.err.println("parseLong(" + val + ", " + start + ", " + end + ", " + radix +
                    ") incorrectly returned " + n);
            throw new RuntimeException();
        } catch (IndexOutOfBoundsException ioob) {
            ; // Expected
        }
    }

    private static void checkNull(int start, int end, int radix) {
        long n = 0;
        try {
            n = Long.parseLong(null, start, end, radix);
            System.err.println("parseLong(null, " + start + ", " + end + ", " + radix +
                    ") incorrectly returned " + n);
            throw new RuntimeException();
        } catch (NullPointerException npe) {
            ; // Expected
        }
    }

    private static void check(long expected, String val, int start, int end, int radix) {
        long n = Long.parseLong(val, start, end, radix);
        if (n != expected)
            throw new RuntimeException("Long.parseLong failed. Expexted: " + expected + " String: \"" +
                    val + "\", start: " + start + ", end: " + end + " radix: " + radix + " Result: " + n);
    }
}
