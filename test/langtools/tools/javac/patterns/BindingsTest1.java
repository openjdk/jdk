/*
 * Copyright (c) 2017, 2026, Oracle and/or its affiliates. All rights reserved.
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
 * @bug 8231827
 * @summary Basic tests for bindings from instanceof
 * @compile BindingsTest1.java
 * @run main BindingsTest1
 */

import java.net.URI;
import java.util.List;
import java.util.function.IntFunction;
import javax.tools.JavaFileObject;
import javax.tools.SimpleJavaFileObject;
import javax.tools.ToolProvider;

public class BindingsTest1 {
    public static boolean Ktrue() { return true; }
    public static void main(String[] args) {
        Object o1 = "hello";
        Integer i = 42;
        Object o2 = i;
        Object o3 = "there";


        // Test for (e matches P).T = { binding variables in P }
        if (o1 instanceof String s) {
            s.length();
        }

        // Test for e1 && e2.T = union(e1.T, e2.T)
        if (o1 instanceof String s && o2 instanceof Integer in) {
            s.length();
            in.intValue();
        }

        // test for e1&&e2 - include e1.T in e2
        if (o1 instanceof String s && s.length()>0) {
            System.out.print("done");
        }

        // Test for (e1 || e2).F = union(e1.F, e2.F)
        if (!(o1 instanceof String s) || !(o3 instanceof Integer in)){
        } else {
            s.length();
            i.intValue();
        }

        // Test for e1||e2 - include e1.F in e2

        if (!(o1 instanceof String s) || s.length()>0) {
            System.out.println("done");
        }

        // Test for e1 ? e2: e3 - include e1.T in e2
        if (o1 instanceof String s ? s.length()>0 : false) {
            System.out.println("done");
        }

        // Test for e1 ? e2 : e3 - include e1.F in e3
        if (!(o1 instanceof String s) ? false : s.length()>0){
            System.out.println("done");
        }

        // Test for (!e).T = e.F

        if (!(!(o1 instanceof String s) || !(o3 instanceof Integer in))){
            s.length();
            i.intValue();
        }

        // Test for (!e).F = e.T
        if (!(o1 instanceof String s)) {

        } else {
            s.length();
        }

        L1: {
            if (o1 instanceof String s) {
                s.length();
            } else {
                break L1;
            }
            s.length();
        }

        L2: {
            if (!(o1 instanceof String s)) {
                break L2;
            } else {
                s.length();
            }
            s.length();
        }

        L4: {
            if (!(o1 instanceof String s)) {
                break L4;
            }
            s.length();
        }

        {
            while (!(o1 instanceof String s)) {
            }

            s.length();
        }

        L5: {
            while (!(o1 instanceof String s)) {
            }

            s.length();
        }

        {
            L6: for ( ;!(o1 instanceof String s); ) {

            }

            s.length();
        }

        {
            L7: do {

            } while (!(o1 instanceof String s));

            s.length();
        }

        {
            while (!(o1 instanceof String s)) {
                L8: break L8;
            }

            s.length();
        }

        {
            for ( ;!(o1 instanceof String s); ) {
                L9: break L9;
            }

            s.length();
        }

        {
            do {
                L10: break L10;
            } while (!(o1 instanceof String s));

            s.length();
        }

        if (o1 instanceof String s) {
            Runnable r1 = new Runnable() {
                @Override
                public void run() {
                    s.length();
                }
            };
            r1.run();
            Runnable r2 = () -> {
                s.length();
            };
            r2.run();
            String s2 = s;
        }

        if (o1 instanceof final String s) {
            Runnable r1 = new Runnable() {
                @Override
                public void run() {
                    s.length();
                }
            };
            r1.run();
            Runnable r2 = () -> {
                s.length();
            };
            r2.run();
            String s2 = s;
        }

        boolean result = (o1 instanceof String a1) ? (o1 instanceof String a2) : (!(o1 instanceof String a3));
        boolean result2 = (o1 instanceof String a1) ? (o1 instanceof String a2) : (!(switch (0) { default -> false; }));

        //binding in an expression lambda:
        if (!((VoidPredicate) () -> o1 instanceof String str && !str.isEmpty()).get()) {
            throw new AssertionError();
        }

        //binding in an block lambda:
        if (!((VoidPredicate) () -> o1 instanceof String str && !str.isEmpty()).get()) {
            throw new AssertionError();
        }

        //binding in an anonymous class:
        if (!new VoidPredicate() { public boolean get() { return o1 instanceof String str && !str.isEmpty();} }.get()) {
            throw new AssertionError();
        }

        if (!switch (i) {
            default:
                if (!(o1 instanceof String str)) {
                    yield false;
                }
                if (str.isEmpty()) {
                    yield true;
                }
                yield true;
            }) {
            throw new AssertionError();
        }

        {
            L: {
                while (!(o1 instanceof String s)) {
                    break L;
                }

                s.length();
            }
        }

        {
            L: {
                for (; !(o1 instanceof String s); ) {
                    break L;
                }

                s.length();
            }
        }

        {
            int j = 0;
            L: while (j++ < 2)
                   if (!(o1 instanceof String s)) {
                       break L;
                   }
        }

        {
            int j = 0;
            L: for (; j++ < 2; )
                   if (!(o1 instanceof String s)) {
                       break L;
                   }
        }

        {
            //"s" in the outter scope does not flow out of the if, but
            //variables inside a lambda or anonymous or local class may:
            L: if (!(o1 instanceof String s)) {
                Runnable r = () -> {
                    NESTED: {
                        if (!(o1 instanceof String n)) {
                            break NESTED;
                        }

                        n.length();
                    }
                };
                break L;
            }
        }

        switch (0) {
            case 0:
                if (!(o1 instanceof String s)) {
                    break;
                }
                s.length();
        }

        //binding in an anonymous class:
        if (!(invokeOnce("") instanceof String s)) {
            throw new AssertionError();
        }

        testAddressReuse1(1);
        testAddressReuse1r(1);
        testAddressReuse2(1);
        testAddressReuse2r(1);
        testAddressReuse3(1);
        testAddressReuse3r(1);
        testAddressReuse4(1);
        testAddressReuse4r(1);
        testAddressReuse5(1);
        testAddressReuse5r(1);

        deeplyNestedLoopTestPerformance();

        {
            do {
                while (true) break;
                break;
            } while (!(o1 instanceof String s1));

            String s1 = ""; //the do-while does not introduce s1 into the scope
        }

        {
            Function l = obj -> {
                if (!(obj instanceof String str)) {
                    return "not String";
                }
                return str;
            };
            if (!"not String".equals(l.apply(1))) {
                throw new AssertionError();
            }
            if (!"String".equals(l.apply("String"))) {
                throw new AssertionError();
            }
        }

        System.out.println("BindingsTest1 complete");
    }

    private static void testAddressReuse1(Object o) {
        for (; !(o instanceof String s) || s.isEmpty(); o = "x") {
        }

        int result1; //intentionally uninitialized variable
        int result2; //intentionally uninitialized variable

        s.length();
    }

    private static void testAddressReuse1r(Object o) {
        for (; !(o instanceof R(String s)) || s.isEmpty(); o = new R("x")) {
        }

        int result1; //intentionally uninitialized variable
        int result2; //intentionally uninitialized variable

        s.length();
    }

    private static void testAddressReuse2(Object o) {
        for (int temp = 0; !(o instanceof String s) || s.isEmpty(); o = "x") {
        }

        int result1; //intentionally uninitialized variable
        int result2; //intentionally uninitialized variable

        s.length();
    }

    private static void testAddressReuse2r(Object o) {
        for (int temp = 0; !(o instanceof R(String s)) || s.isEmpty(); o = new R("x")) {
        }

        int result1; //intentionally uninitialized variable
        int result2; //intentionally uninitialized variable

        s.length();
    }

    private static void testAddressReuse3(Object o) {
        int x;
        for (int temp = 0; !(o instanceof String s) || s.isEmpty(); o = "x") {
            x = 0;
        }

        int result1; //intentionally uninitialized variable
        int result2; //intentionally uninitialized variable

        s.length();
    }

    private static void testAddressReuse3r(Object o) {
        int x;
        for (int temp = 0; !(o instanceof R(String s)) || s.isEmpty(); o = new R("x")) {
            x = 0;
        }

        int result1; //intentionally uninitialized variable
        int result2; //intentionally uninitialized variable

        s.length();
    }

    private static void testAddressReuse4(Object o) {
        int x;
        while (!(o instanceof String s) || s.isEmpty()) {
            x = 0;
            o = "x";
        }

        int result1; //intentionally uninitialized variable
        int result2; //intentionally uninitialized variable

        s.length();
    }

    private static void testAddressReuse4r(Object o) {
        int x;
        while (!(o instanceof R(String s)) || s.isEmpty()) {
            x = 0;
            o = new R("x");
        }

        int result1; //intentionally uninitialized variable
        int result2; //intentionally uninitialized variable

        s.length();
    }

    private static void testAddressReuse5(Object o) {
        int x;
        do {
            x = 0;
            o = "x";
        } while (!(o instanceof String s) || s.isEmpty());

        int result1; //intentionally uninitialized variable
        int result2; //intentionally uninitialized variable

        s.length();
    }

    private static void testAddressReuse5r(Object o) {
        int x;
        do {
            x = 0;
            o = new R("x");
        } while (!(o instanceof R(String s)) || s.isEmpty());

        int result1; //intentionally uninitialized variable
        int result2; //intentionally uninitialized variable

        s.length();
    }

    private static void testAssingBlankInForLoopInit(Object o) {
        final int x;
        for (int temp = x = 0; temp < 10 ; temp++) {
        }
    }

    private static void deeplyNestedLoopTestPerformance() {
        deeplyNestedLoopTestPerformance(_ -> "do {",
                                        _ -> """
                                             o = "";
                                             } while (!(o instanceof String s));
                                             """);
        deeplyNestedLoopTestPerformance(_ -> "while (!(o instanceof String s)) {",
                                        _ -> """
                                             o = "";
                                             }
                                             """);
        deeplyNestedLoopTestPerformance(_ -> "for (;!(o instanceof String s);) {",
                                        _ -> """
                                             o = "";
                                             }
                                             """);
        deeplyNestedLoopTestPerformance("""
                                        void test() {
                                            doRun(o -> {
                                        """,
                                        idx -> "if (o instanceof String s" + idx + ") do {",
                                        idx -> "s" + idx + " = null;} while (o != null);",
                                        """
                                            });
                                        }
                                        <E extends Throwable> void doRun(I<E> i) throws E {}
                                        interface I<E extends Throwable> {
                                            public void run(Object o) throws E;
                                        }
                                        """);
    }

    private static void deeplyNestedLoopTestPerformance(IntFunction<CharSequence> start,
                                                        IntFunction<CharSequence> end) {
        deeplyNestedLoopTestPerformance("void test(Object o) {\n",
                                        start,
                                        end,
                                        "}");
    }
    private static void deeplyNestedLoopTestPerformance(String prefix,
                                                        IntFunction<CharSequence> start,
                                                        IntFunction<CharSequence> end,
                                                        String suffix) {
        final int depth = 50;
        StringBuilder code = new StringBuilder();
        code.append("""
                    class Test {
                    """);
        code.append(prefix);
        for (int i = 0; i < depth; i++) {
            code.append(start.apply(i));
        }
        for (int i = depth - 1; i >= 0; i--) {
            code.append(end.apply(i));
        }
        code.append(suffix);
        code.append("""
                    }
                    """);
        JavaFileObject sourceFile =
                SimpleJavaFileObject.forSource(URI.create("mem://Test.java"), code.toString());

        Boolean result =
            ToolProvider.getSystemJavaCompiler()
                        .getTask(null, null, null, null, null, List.of(sourceFile))
                        .call();

        if (!result) {
            throw new AssertionError("Incorrect compilation result.");
        }
    }

    interface VoidPredicate {
        public boolean get();
    }
    interface Function {
        public Object apply(Object o);
    }
    record R(String s) {}
    static boolean id(boolean b) {
        return b;
    }
    private static boolean invoked;
    static Object invokeOnce(Object val) {
        if (invoked) {
            throw new IllegalStateException();
        } else {
            invoked = true;
            return val;
        }
    }
}
