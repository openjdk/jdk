/*
 * Copyright (c) 2018, 2026, Oracle and/or its affiliates. All rights reserved.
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
 * @bug 8202462 8340565 8397227 8395948
 * @summary {@index} may cause duplicate labels
 * @library /tools/lib ../../lib
 * @modules jdk.javadoc/jdk.javadoc.internal.tool
 * @build javadoc.tester.* toolbox.ToolBox builder.ClassBuilder
 * @run main TestIndexTaglet
 */


import java.nio.file.Path;

import builder.ClassBuilder;
import builder.ClassBuilder.MethodBuilder;
import toolbox.ToolBox;

import javadoc.tester.JavadocTester;

public class TestIndexTaglet extends JavadocTester {

    final ToolBox tb;

    public static void main(String... args) throws Exception {
        var tester = new TestIndexTaglet();
        tester.runTests();
    }

    TestIndexTaglet() {
        tb = new ToolBox();
    }

    @Test
    public void test(Path base) throws Exception {
        Path srcDir = base.resolve("src");
        Path outDir = base.resolve("out");

        MethodBuilder method = MethodBuilder
                .parse("public void func(A a) {}")
                .setComments("test description with {@index search_phrase_a class a}");

        new ClassBuilder(tb, "pkg.A")
                .setModifiers("public", "class")
                .addMembers(method)
                .write(srcDir);

        javadoc("-d", outDir.toString(),
                "-sourcepath", srcDir.toString(),
                "pkg");

        checkExit(Exit.OK);

        checkOrder("pkg/A.html",
                "<h2>Method Details</h2>\n",
                """
                    <div class="block">test description with <span id="search_phrase_a" class="searc\
                    h-tag-result">search_phrase_a</span></div>""");

        checkOrder("pkg/A.html",
                "<h2>Method Summary</h2>\n",
                """
                    <div class="block">test description with search_phrase_a</div>""");

        checkOrder("search-tags.html",
                """
                    <h1>Search Tags</h1>""",
                """
                    <div class="caption"><span>Search Tags Summary</span></div>
                    <div class="summary-table three-column-summary">
                    <div class="table-header col-first">Search Tag</div>
                    <div class="table-header col-second">Description</div>
                    <div class="table-header col-last">Defined In</div>""",
                """
                    <div class="col-first even-row-color">search_phrase_a</div>
                    <div class="col-second even-row-color">class a</div>
                    <div class="col-last even-row-color">
                    <div class="block"><code><a href="pkg/A.html#search_phrase_a">pkg.A.func(A)</a></code></div>""");
    }

    @Test
    public void testIndexWithinATag(Path base) throws Exception {
        Path srcDir = base.resolve("src");
        Path outDir = base.resolve("out");

        new ClassBuilder(tb, "pkg2.A")
                .setModifiers("public", "class")
                .addMembers(MethodBuilder.parse("public void func(){}")
                        .setComments("a within a : <a href='..'>{@index check}</a>"))
                .write(srcDir);

        javadoc("-d", outDir.toString(),
                "-sourcepath", srcDir.toString(),
                "pkg2");

        checkExit(Exit.OK);

        checkOutput(Output.OUT, true,
                "warning: {@index} tag, which expands to <a>, within <a>");
    }

    @Test
    public void testDuplicateReferences(Path base) throws Exception {
        Path srcDir = base.resolve("src");
        Path outDir = base.resolve("out");

        new ClassBuilder(tb, "pkg.A")
                .setModifiers("public", "class")
                .setComments("This is a class. Here is {@index foo first}.")
                .addMembers(MethodBuilder.parse("public void m() {}")
                        .setComments("This is a method. Here is {@index foo second}."))
                .write(srcDir);

        javadoc("-d", outDir.toString(),
                "-sourcepath", srcDir.toString(),
                "pkg");

        checkExit(Exit.OK);

        checkOutput("pkg/A.html", true,
                """
                    This is a class. Here is <span id="foo" class="search-tag-result">foo</span>.""",
                """
                    This is a method. Here is <span id="foo-1" class="search-tag-result">foo</span>.""");

        checkOrder("search-tags.html",
                """
                    <div class="col-first even-row-color">foo</div>
                    <div class="col-second even-row-color">first</div>
                    <div class="col-last even-row-color">
                    <div class="block"><code><a href="pkg/A.html#foo">class pkg.A</a></code>, <code\
                    ><a href="pkg/A.html#foo-1">pkg.A.m()</a></code></div>""");
    }

    @Test
    public void testLongAttribute(Path base) throws Exception {
        Path srcDir = base.resolve("src");
        Path outDir = base.resolve("out");

        new ClassBuilder(tb, "pkg.A")
                .setModifiers("public", "class")
                .setComments("A {@index class before <span data-value=" + "x".repeat(100_000) + ">inside</span> after}.")
                .write(srcDir);

        javadoc("-d", outDir.toString(),
                "-sourcepath", srcDir.toString(),
                "pkg");

        checkExit(Exit.OK);

        checkOutput("pkg/A.html", true,
                """
                    <div class="block">A <span id="class" class="search-tag-result">class</span>.</div>""");

        checkOutput("tag-search-index.js", true,
                """
                    {"l":"class","h":"class pkg.A","d":"before inside after","u":"pkg/A.html#class"}""");

        checkOrder("search-tags.html",
                """
                    <div class="col-first even-row-color">class</div>
                    <div class="col-second even-row-color">before inside after</div>
                    <div class="col-last even-row-color">
                    <div class="block"><code><a href="pkg/A.html#class">class pkg.A</a></code></div>
                    """);
    }

    @Test
    public void testRichDescription(Path base) throws Exception {
        Path srcDir = base.resolve("src");
        Path outDir = base.resolve("out");

        new ClassBuilder(tb, "pkg.A")
                .setModifiers("public", "class")
                .setComments("A class with a {@index \"search tag\" before &lt; {@literal &} {@code &gt;} after}.")
                .write(srcDir);

        javadoc("-d", outDir.toString(),
                "-sourcepath", srcDir.toString(),
                "pkg");

        checkExit(Exit.OK);

        checkOutput("pkg/A.html", true,
                """
                        <div class="block">A class with a <span id="searchtag" class="search-tag-result">search tag</span>.</div>
                        """);

        checkOutput("index-all.html", true,
                """
                        <dt><a href="pkg/A.html#searchtag" class="search-tag-link">search tag</a> - Search tag in class pkg.A</dt>
                        <dd>before &lt; &amp; &amp;gt; after</dd>
                        </dl>
                        """);

        checkOutput("tag-search-index.js", true,
                """
                        {"l":"search tag","h":"class pkg.A","d":"before < & &gt; after","u":"pkg/A.html#searchtag"}""");

        checkOrder("search-tags.html",
                """
                        <div class="col-first even-row-color">search tag</div>
                        <div class="col-second even-row-color">before &lt; &amp; &amp;gt; after</div>
                        """);
    }
}
