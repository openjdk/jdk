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
package parsers.xinclude;

import jdk.test.lib.Utils;
import org.junit.jupiter.api.Test;
import org.w3c.dom.Node;

import javax.xml.parsers.DocumentBuilderFactory;
import java.io.File;

import static org.junit.jupiter.api.Assertions.assertEquals;
import static org.junit.jupiter.api.Assertions.fail;

/**
 * @test
 * @bug 8398313
 * @summary Tests XInclude. Refer to individual tests.
 * @modules java.xml
 * @library /javax/xml/jaxp/libs /test/lib
 * @run junit parsers.xinclude.XIncludeTest
 */
public class XIncludeTest {
    /*
     * Verifies that text following an XInclude stays inside the root element
     * when the included document contains an empty entity reference.
     */
    @Test
    void testTextAfterInclude() throws Exception {
        var source = new File(Utils.TEST_SRC, "XInclude1.xml");
        var factory = DocumentBuilderFactory.newDefaultNSInstance();
        factory.setXIncludeAware(true);
        factory.setExpandEntityReferences(false);

        var doc = factory.newDocumentBuilder().parse(source);
        var child = doc.getDocumentElement().getFirstChild();
        var tail = child == null ? null : child.getNextSibling();
        if (tail == null) {
            /**
             * Unpatched: The parser attaches the text node "Y" directly to the "Document",
             * after the root element due to an extra end-of-entity callback.
             */
            var last = doc.getLastChild();
            fail("Expected Y after child inside root. Last document child is "
                    + last.getNodeName() + "(" + last.getNodeValue() + ")");
        }

        /**
         * Expected: The root has two children in order, the included "child" element
         * and the text node "Y". Inclusion replaces only the "xi:include" element
         * in its parent’s list of children. See XInclude 1.0 chapter 4.5
         * (https://www.w3.org/TR/2006/REC-xinclude-20061115/#creating-result)
         */
        assertEquals("child", child.getNodeName());
        assertEquals(Node.TEXT_NODE, tail.getNodeType());
        assertEquals("Y", tail.getNodeValue());
    }
}
