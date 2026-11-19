/*
 * Copyright (c) 2024, 2026, Oracle and/or its affiliates. All rights reserved.
 * DO NOT ALTER OR REMOVE COPYRIGHT NOTICES OR THIS FILE HEADER.
 *
 * This code is free software; you can redistribute it and/or modify it
 * under the terms of the GNU General Public License version 2 only, as
 * published by the Free Software Foundation.  Oracle designates this
 * particular file as subject to the "Classpath" exception as provided
 * by Oracle in the LICENSE file that accompanied this code.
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
package jdk.jpackage.internal.util;

import static jdk.jpackage.internal.util.function.ExceptionBox.toUnchecked;

import java.io.IOException;
import java.io.Writer;
import java.lang.reflect.Proxy;
import java.nio.file.Files;
import java.nio.file.Path;
import java.util.List;
import java.util.Optional;
import java.util.stream.IntStream;
import java.util.stream.Stream;
import javax.xml.XMLConstants;
import javax.xml.parsers.DocumentBuilder;
import javax.xml.parsers.DocumentBuilderFactory;
import javax.xml.parsers.ParserConfigurationException;
import javax.xml.stream.XMLOutputFactory;
import javax.xml.stream.XMLStreamException;
import javax.xml.stream.XMLStreamWriter;
import javax.xml.transform.Result;
import javax.xml.transform.Source;
import javax.xml.transform.TransformerException;
import javax.xml.transform.TransformerFactory;
import javax.xml.transform.dom.DOMResult;
import javax.xml.transform.stax.StAXResult;
import javax.xml.xpath.XPath;
import javax.xml.xpath.XPathConstants;
import javax.xml.xpath.XPathExpressionException;
import org.w3c.dom.NamedNodeMap;
import org.w3c.dom.Node;
import org.w3c.dom.NodeList;
import org.xml.sax.ErrorHandler;
import org.xml.sax.SAXException;
import org.xml.sax.SAXParseException;


public final class XmlUtils {

    @FunctionalInterface
    public interface XmlConsumerNoArg {
        void accept() throws IOException, XMLStreamException;
    }

    public static XmlConsumer toXmlConsumer(XmlConsumerNoArg xmlConsumer) {
        return xml -> xmlConsumer.accept();
    }

    public static void createXml(Path dstFile, XmlConsumer xmlConsumer) throws IOException {
        XMLOutputFactory xmlFactory = XMLOutputFactory.newInstance();
        Files.createDirectories(dstFile.getParent());
        try (Writer w = Files.newBufferedWriter(dstFile)) {
            // Wrap with pretty print proxy
            XMLStreamWriter xml = (XMLStreamWriter) Proxy.newProxyInstance(XMLStreamWriter.class.getClassLoader(),
                    new Class<?>[]{XMLStreamWriter.class},
                    new PrettyPrintHandler(xmlFactory.createXMLStreamWriter(w)));
            xml.writeStartDocument();
            xmlConsumer.accept(xml);
            xml.writeEndDocument();
            xml.flush();
            xml.close();
        } catch (XMLStreamException ex) {
            throw toUnchecked(ex);
        }
    }

    public static void createXml(Node root, XmlConsumer xmlConsumer) throws IOException {
        createXml(new DOMResult(root), xmlConsumer);
    }

    public static DOMResult createXml(XmlConsumer xmlConsumer) throws IOException {
        var dom = new DOMResult(initDocumentBuilder().newDocument());
        createXml(dom, xmlConsumer);
        return dom;
    }

    public static void createXml(DOMResult dom, XmlConsumer xmlConsumer) throws IOException {
        try {
            var xml = XMLOutputFactory.newInstance().createXMLStreamWriter(dom);
            xmlConsumer.accept(xml);
            xml.flush();
            xml.close();
        } catch (XMLStreamException ex) {
            throw toUnchecked(ex);
        }
    }

    public static void concatXml(XMLStreamWriter xml, Source... sources) throws XMLStreamException, IOException {
        concatXml(xml, List.of(sources));
    }

    public static void concatXml(XMLStreamWriter xml, Iterable<? extends Source> sources)
            throws XMLStreamException, IOException {
        xml = (XMLStreamWriter) Proxy.newProxyInstance(XMLStreamWriter.class.getClassLoader(),
                new Class<?>[]{XMLStreamWriter.class},
                new SkipDocumentHandler(xml));
        try {
            TransformerFactory tf = initTransformerFactory();
            Result result = new StAXResult(xml);
            for (Source src : sources) {
                tf.newTransformer().transform(src, result);
            }
        } catch (TransformerException ex) {
            // Should never happen
            throw new RuntimeException(ex);
        }
    }

    public static DocumentBuilder initDocumentBuilder() {
        try {
            return configure(initDocumentBuilderFactory().newDocumentBuilder());
        } catch (ParserConfigurationException ex) {
            throw new IllegalStateException(ex);
        }
    }

    public static TransformerFactory initTransformerFactory() {
        var tf = TransformerFactory.newInstance();
        tf.setAttribute(XMLConstants.ACCESS_EXTERNAL_DTD, "");
        tf.setAttribute(XMLConstants.ACCESS_EXTERNAL_STYLESHEET, "");
        return tf;
    }

    /**
     * Constructs a non-validating, non-namespace-aware DOM builder factory.
     * <p>
     * The returned factory allows embedded DTD and entity definitions.
     * It will not follow external DTD.
     * It will expand external entities as empty strings.
     *
     * @return the DOM builder factory
     */
    public static DocumentBuilderFactory initDocumentBuilderFactory() {
        var dbf = DocumentBuilderFactory.newDefaultInstance();
        try {

            dbf.setFeature("http://apache.org/xml/features/nonvalidating/load-external-dtd", false);

            //
            // Resolve external entities to empty strings.
            // It seems to be equivalent to setting an EntityResolver that resolves an external entity to an empty string:
            //
            // var db = dbf.newDocumentBuilder();
            // db.setEntityResolver((publicId, systemId) -> {
            //     return new InputSource(new StringReader(""));
            // });
            //
            dbf.setFeature("http://xml.org/sax/features/external-general-entities", false);
            dbf.setFeature("http://xml.org/sax/features/external-parameter-entities", false);

        } catch (ParserConfigurationException ex) {
            throw new IllegalStateException(ex);
        }
        return dbf;
    }

    public static DocumentBuilder configure(DocumentBuilder db) {
        // Default error handler of Xerces parser echoes errors to stderr.
        // Custom error handler doesn't.
        db.setErrorHandler(DEFAULT_ERROR_HANDLER);
        return db;
    }

    public static Stream<Node> queryNodes(Node xml, XPath xPath, String xpathExpr) throws XPathExpressionException {
        return toStream((NodeList) xPath.evaluate(xpathExpr, xml, XPathConstants.NODESET));
    }

    public static Stream<Node> toStream(NodeList nodes) {
        return Optional.ofNullable(nodes).map(v -> {
            return IntStream.range(0, v.getLength()).mapToObj(v::item);
        }).orElseGet(Stream::of);
    }

    public static Stream<Node> toStream(NamedNodeMap nodes) {
        return Optional.ofNullable(nodes).map(v -> {
            return IntStream.range(0, v.getLength()).mapToObj(v::item);
        }).orElseGet(Stream::of);
    }

    // Silent alternative to com.sun.org.apache.xerces.internal.util.DefaultErrorHandler
    // DefaultErrorHandler logs exceptions to stderr. We don't need it.
    private final static ErrorHandler DEFAULT_ERROR_HANDLER = new ErrorHandler() {

        @Override
        public void warning(SAXParseException exception) throws SAXException {
            // Ignore
        }

        @Override
        public void error(SAXParseException exception) throws SAXException {
            // Ignore
        }

        @Override
        public void fatalError(SAXParseException exception) throws SAXException {
            throw exception;
        }

    };
}
