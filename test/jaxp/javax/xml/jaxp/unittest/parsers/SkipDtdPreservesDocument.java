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
 * @summary Skipping a DTD must preserve the document content
 * @run junit ${test.main.class}
 */

import java.io.StringReader;
import java.util.stream.Stream;

import javax.xml.parsers.DocumentBuilderFactory;
import javax.xml.stream.XMLInputFactory;
import javax.xml.stream.XMLStreamConstants;
import javax.xml.stream.XMLStreamReader;

import org.junit.jupiter.params.ParameterizedTest;
import org.junit.jupiter.params.provider.MethodSource;

import org.w3c.dom.Document;
import org.xml.sax.InputSource;

import static org.junit.jupiter.api.Assertions.assertEquals;

public class SkipDtdPreservesDocument {

    /*
     * Each internal subset contains a premature "]>" followed by
     * markup resembling a document element. The actual document
     * element follows the end of the internal subset.
     */
    private static Stream<String> xmlDocuments() {
        return Stream.of(
                // Double-quoted entity value.
                "<!DOCTYPE r [<!ENTITY e \"]><r>EVIL</r><?pi \">]>"
                        + "<r>GOOD</r><?z ?>",

                // Single-quoted entity value.
                "<!DOCTYPE r [<!ENTITY e ']><r>EVIL</r>'>]>"
                        + "<r>GOOD</r>",

                // DTD comment.
                "<!DOCTYPE r [<!-- ]><r>EVIL</r> -->]>"
                        + "<r>GOOD</r>",

                // DTD processing instruction.
                "<!DOCTYPE r [<?pi ]><r>EVIL</r> ?>]>"
                        + "<r>GOOD</r>"
        );
    }

    @ParameterizedTest
    @MethodSource("xmlDocuments")
    public void testDom(String xml) throws Exception {
        DocumentBuilderFactory factory =
                DocumentBuilderFactory.newInstance();
        factory.setAttribute("jdk.xml.dtd.support", "ignore");

        Document document = factory.newDocumentBuilder().parse(
                new InputSource(new StringReader(xml)));

        assertEquals("r", document.getDocumentElement().getTagName());
        assertEquals("GOOD",
                document.getDocumentElement().getTextContent());
    }

    @ParameterizedTest
    @MethodSource("xmlDocuments")
    public void testStax(String xml) throws Exception {
        XMLInputFactory factory = XMLInputFactory.newFactory();
        factory.setProperty(XMLInputFactory.SUPPORT_DTD, false);

        XMLStreamReader reader =
                factory.createXMLStreamReader(new StringReader(xml));

        try {
            StringBuilder text = new StringBuilder();
            int elementCount = 0;

            while (reader.hasNext()) {
                int event = reader.next();

                if (event == XMLStreamConstants.START_ELEMENT) {
                    assertEquals("r", reader.getLocalName());
                    elementCount++;
                } else if (event == XMLStreamConstants.CHARACTERS) {
                    text.append(reader.getText());
                }
            }

            assertEquals(1, elementCount);
            assertEquals("GOOD", text.toString());
        } finally {
            reader.close();
        }
    }
}
