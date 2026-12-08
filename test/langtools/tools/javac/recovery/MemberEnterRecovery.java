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
 * @bug 8398552
 * @summary Verify error recovery w.r.t. MemberEnter
 * @library /tools/lib
 * @modules jdk.compiler/com.sun.tools.javac.api
 *          jdk.compiler/com.sun.tools.javac.main
 * @build toolbox.ToolBox toolbox.JavacTask
 * @run junit MemberEnterRecovery
 */

import java.io.IOException;
import java.nio.file.Files;
import java.nio.file.Path;
import java.util.List;

import static org.junit.jupiter.api.Assertions.*;
import org.junit.jupiter.api.Test;
import org.junit.jupiter.api.TestInfo;

import toolbox.JavacTask;
import toolbox.Task.Expect;
import toolbox.Task.OutputKind;
import toolbox.ToolBox;

public class MemberEnterRecovery {

    private final Path base;
    private final ToolBox tb = new ToolBox();

    public MemberEnterRecovery(TestInfo info) throws IOException {
        base = Path.of(info.getTestMethod().orElseThrow().getName());
        Files.createDirectories(base);
    }

    @Test
    public void testEnumParameter() throws Exception {
        String code = """
                      class C {
                          void test(enum s) {
                          }
                      }
                      enum E {
                          A;
                          void test1(enum s[]) {
                          }
                          void test1(enum... s) {
                          }
                      }
                      record R1(enum s) {}
                      record R2(enum s[]) {}
                      record R3(enum... s) {}
                      """;
        List<String> actual = new JavacTask(tb)
                .options("-XDrawDiagnostics", "-XDdev", "-XDshould-stop.at=WARN")
                .sources(code)
                .outdir(base)
                .run(Expect.FAIL)
                .writeAll()
                .getOutputLines(OutputKind.DIRECT);

        List<String> expected = List.of(
                "C.java:2:15: compiler.err.enum.as.identifier",
                "C.java:7:16: compiler.err.enum.as.identifier",
                "C.java:9:16: compiler.err.enum.as.identifier",
                "C.java:12:11: compiler.err.enum.as.identifier",
                "C.java:13:11: compiler.err.enum.as.identifier",
                "C.java:13:17: compiler.err.record.component.and.old.array.syntax",
                "C.java:14:11: compiler.err.enum.as.identifier",
                "7 errors"
        );

        assertEquals(expected, actual);
    }

}
