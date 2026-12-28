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
 * @bug 8398818
 * @library /test/lib /test/jdk/java/net/httpclient/lib
 * @build jdk.test.lib.net.SimpleSSLContext
 *        jdk.httpclient.test.lib.common.HttpServerAdapters
 *        ReferenceTracker
 * @run junit/othervm -Djdk.internal.httpclient.debug=true
 *                     -Djdk.httpclient.HttpClient.log=requests,responses,errors
 *                     ${test.main.class}
 * @summary Verify that late 100 or 1xx response coming after or before 100 are
 *  dropped and not relayed as final responses to the BodyHandler.
 */

import java.io.ByteArrayOutputStream;
import java.io.Closeable;
import java.io.IOException;
import java.io.InputStream;
import java.io.OutputStream;
import java.net.InetAddress;
import java.net.ServerSocket;
import java.net.Socket;
import java.net.URI;
import java.net.http.HttpClient;
import java.net.http.HttpClient.Version;
import java.net.http.HttpRequest;
import java.net.http.HttpRequest.BodyPublishers;
import java.net.http.HttpRequest.Builder;
import java.net.http.HttpResponse;
import java.net.http.HttpResponse.BodyHandlers;
import java.nio.charset.StandardCharsets;
import java.util.List;
import java.util.Locale;
import java.util.concurrent.ConcurrentHashMap;
import java.util.concurrent.ConcurrentMap;
import java.util.concurrent.Executor;
import java.util.concurrent.ExecutorService;
import java.util.concurrent.Executors;
import java.util.concurrent.atomic.AtomicInteger;
import java.util.concurrent.atomic.AtomicLong;
import java.util.concurrent.atomic.AtomicReference;
import java.util.stream.Stream;
import javax.net.ssl.SSLContext;

import jdk.test.lib.net.SimpleSSLContext;
import jdk.httpclient.test.lib.common.HttpServerAdapters;

import static java.lang.System.out;
import static java.lang.System.err;
import static java.net.http.HttpClient.Version.HTTP_1_1;
import static java.net.http.HttpClient.Version.HTTP_2;
import static java.net.http.HttpClient.Version.HTTP_3;
import static java.net.http.HttpOption.H3_DISCOVERY;

import org.junit.jupiter.api.AfterAll;

import static java.net.http.HttpOption.Http3DiscoveryMode.HTTP_3_URI_ONLY;
import static org.junit.jupiter.api.Assertions.assertEquals;

import org.junit.jupiter.api.Assumptions;
import org.junit.jupiter.api.BeforeAll;
import org.junit.jupiter.api.extension.BeforeEachCallback;
import org.junit.jupiter.api.extension.ExtensionContext;
import org.junit.jupiter.api.extension.RegisterExtension;
import org.junit.jupiter.api.extension.TestWatcher;
import org.junit.jupiter.params.ParameterizedTest;
import org.junit.jupiter.params.provider.Arguments;
import org.junit.jupiter.params.provider.MethodSource;

public class Response1xxAfterTimeout implements HttpServerAdapters {

    private static final SSLContext sslContext = SimpleSSLContext.findSSLContext();
    private static Http11Server httpsTestServer;  // HTTPS ( http/1.1  )
    private static HttpTestServer https2TestServer;  // HTTP/2 ( h2  )
    private static HttpTestServer http3TestServer;  // HTTP/3 ( h3  )
    private static String httpsURI;
    private static String https2URI;
    private static String http3URI;

    private static final String REQUEST = """
                   Passent les jours et passent les semaines
                   Ni temps passé
                   Ni les amours reviennent
                   Sous le pont Mirabeau coule la Seine
                   Vienne la nuit sonne l'heure
                   Les jours s'en vont je demeure
                   """;

    // a shared executor helps reduce the amount of threads created by the test
    static final TestExecutor executor = new TestExecutor(Executors.newCachedThreadPool());
    static final ConcurrentMap<String, Throwable> FAILURES = new ConcurrentHashMap<>();
    static volatile boolean tasksFailed;
    static final AtomicLong serverCount = new AtomicLong();
    static final AtomicLong clientCount = new AtomicLong();
    static final long start = System.nanoTime();
    public static String now() {
        long now = System.nanoTime() - start;
        long secs = now / 1000_000_000;
        long mill = (now % 1000_000_000) / 1000_000;
        long nan = now % 1000_000;
        return String.format("[%d s, %d ms, %d ns] ", secs, mill, nan);
    }

    private static final ReferenceTracker TRACKER = ReferenceTracker.INSTANCE;

    static class TestExecutor implements Executor, Closeable {
        final AtomicLong tasks = new AtomicLong();
        ExecutorService executor;
        TestExecutor(ExecutorService executor) {
            this.executor = executor;
        }

        @Override
        public void execute(Runnable command) {
            long id = tasks.incrementAndGet();
            executor.execute(() -> {
                try {
                    command.run();
                } catch (Throwable t) {
                    tasksFailed = true;
                    out.printf(now() + "Task %s failed: %s%n", id, t);
                    err.printf(now() + "Task %s failed: %s%n", id, t);
                    FAILURES.putIfAbsent("Task " + id, t);
                    throw t;
                }
            });
        }

        // for cleanup...
        @Override
        public void close() { executor.close(); }
        public void shutdownNow() { executor.shutdownNow(); }
    }

    private static boolean stopAfterFirstFailure() {
        return Boolean.getBoolean("jdk.internal.httpclient.debug");
    }

    static final class TestStopper implements TestWatcher, BeforeEachCallback {
        final AtomicReference<String> failed = new AtomicReference<>();
        TestStopper() { }
        @Override
        public void testFailed(ExtensionContext context, Throwable cause) {
            if (stopAfterFirstFailure()) {
                String msg = "Aborting due to: " + cause;
                failed.compareAndSet(null, msg);
                FAILURES.putIfAbsent(context.getDisplayName(), cause);
                out.printf("%nTEST FAILED: %s%s%n\tAborting due to %s%n%n",
                        now(), context.getDisplayName(), cause);
                err.printf("%nTEST FAILED: %s%s%n\tAborting due to %s%n%n",
                        now(), context.getDisplayName(), cause);
            }
        }

        @Override
        public void beforeEach(ExtensionContext context) {
            String msg = failed.get();
            Assumptions.assumeTrue(msg == null, msg);
        }
    }

    @RegisterExtension
    static final TestStopper stopper = new TestStopper();

    @AfterAll
    static final void printFailedTests() {
        out.println("\n=========================");
        try {
            out.printf("%n%sCreated %d servers and %d clients%n",
                    now(), serverCount.get(), clientCount.get());
            if (FAILURES.isEmpty()) return;
            out.println("Failed tests: ");
            FAILURES.entrySet().forEach((e) -> {
                out.printf("\t%s: %s%n", e.getKey(), e.getValue());
                e.getValue().printStackTrace(out);
                e.getValue().printStackTrace();
            });
            if (tasksFailed) {
                out.println("WARNING: Some tasks failed");
            }
        } finally {
            out.println("\n=========================\n");
        }
    }

    private HttpClient makeNewClient() {
        clientCount.incrementAndGet();
        HttpClient client =  newClientBuilderForH3()
                .proxy(HttpClient.Builder.NO_PROXY)
                .executor(executor)
                .sslContext(sslContext)
                .build();
        return TRACKER.track(client);
    }

    static Stream<Arguments> variants() {
        return List.of(
                Arguments.of(HTTP_1_1, true),
                Arguments.of(HTTP_2, true),
                Arguments.of(HTTP_3, true)
        ).stream();
    }

    String uriString(Version version) {
        return switch (version) {
            case HTTP_1_1 -> httpsURI;
            case HTTP_2 -> https2URI;
            case HTTP_3 -> http3URI;
        };
    }

    private String expectedResponse(Version version) {
        // our Http11Server echoes the request body, but
        // our HTTP/2 and HTTP/3 handlers send back an empty response
        return version == HTTP_1_1 ? REQUEST : "";
    }

    @ParameterizedTest
    @MethodSource("variants")
    public void test(Version version, boolean expectContinue) throws Exception {
        err.printf("%n%nXXXXX ====== xxxxx %s expectContinue=%s xxxxx ====== XXXXX%n%n", version, expectContinue);
        try (HttpClient client = makeNewClient()) {
            URI uri = URI.create(uriString(version));
            Builder builder = HttpRequest.newBuilder(uri)
                    .version(version)
                    .POST(BodyPublishers.ofString(REQUEST));
            if (version == HTTP_3) {
                out.println("Using config " + HTTP_3_URI_ONLY);
                builder.setOption(H3_DISCOVERY, HTTP_3_URI_ONLY);
            }
            if (expectContinue) builder.expectContinue(expectContinue);
            HttpRequest request = builder.build();

            HttpResponse<String> response = client.send(request, BodyHandlers.ofString());
            out.println("Response #1: " + response);
            out.println("Version  #1: " + response.version());
            assertEquals(200, response.statusCode(), "first response status");
            assertEquals(version, response.version(), "first response version");
            assertEquals(expectedResponse(version), response.body(), "first response body");
            String label1 = response.connectionLabel().get();

            response = client.send(request, BodyHandlers.ofString());
            out.println("Response #2: " + response);
            out.println("Version  #2: " + response.version());
            assertEquals(200, response.statusCode(), "second response status");
            assertEquals(version, response.version(), "second response version");
            assertEquals(expectedResponse(version), response.body(), "second response body");
            String label2 = response.connectionLabel().get();

            assertEquals(label1, label2, "expected the same connection would be used");
        }
    }

    @BeforeAll
    public static void setup() throws Exception {
        // HTTP/2
        HttpTestHandler handler = new Handler();

        ServerSocket serverSocket = sslContext.getServerSocketFactory()
                .createServerSocket(0, 0, InetAddress.getLoopbackAddress());
        httpsTestServer = new Http11Server(serverSocket);
        httpsURI = "https://" + httpsTestServer.serverAuthority() + "/http_1_1/x";

        https2TestServer = HttpTestServer.create(HTTP_2, sslContext);
        https2TestServer.addHandler(handler, "/http_2/");
        https2URI = "https://" + https2TestServer.serverAuthority() + "/http_2/x";

        http3TestServer = HttpTestServer.create(HTTP_3_URI_ONLY, sslContext);
        http3TestServer.addHandler(handler, "/http_3/");
        http3URI = "https://" + http3TestServer.serverAuthority() + "/http_3/x";

        serverCount.addAndGet(3);
        httpsTestServer.start();
        https2TestServer.start();
        http3TestServer.start();
    }

    @AfterAll
    public static void teardown() throws Exception {
        Thread.sleep(100);
        AssertionError fail = TRACKER.check(500);
        try {
            if (httpsTestServer != null)  httpsTestServer.stop();
            if (https2TestServer != null) https2TestServer.stop();
            if (http3TestServer != null)  http3TestServer.stop();
            if (fail == null) executor.close();
            else executor.shutdownNow();
        } finally {
            if (fail != null) {
                 throw fail;
            }
        }
    }

    static class Handler implements HttpTestHandler {

        public Handler() {}

        static final AtomicInteger invocation = new AtomicInteger();

        @Override
        public void handle(HttpTestExchange t)
                throws IOException {
            try {
                URI uri = t.getRequestURI();
                err.printf("Handler received request for %s\n", uri);
                out.printf("Handler received request for %s\n", uri);
                InputStream is = t.getRequestBody();
                if ((invocation.incrementAndGet() % 2) == 0) {
                    t.sendResponseHeaders(102, -1);
                }
                is.read();
                if ((invocation.get() % 2) == 0) {
                    t.sendResponseHeaders(102, -1);
                }
                t.sendResponseHeaders(100, -1);
                if ((invocation.get() % 2) == 0) {
                    t.sendResponseHeaders(102, -1);
                    t.sendResponseHeaders(100, -1);
                }
                try (is) {
                    while (is.read() != -1) ;
                }
                if ((invocation.get() % 2) == 1) {
                    err.printf("Server sending %d - chunked\n", 200);
                    t.sendResponseHeaders(200, -1);
                    OutputStream os = t.getResponseBody();
                    os.close();
                } else {
                    err.printf("Server sending %d - 0 length\n", 200);
                    t.sendResponseHeaders(200, 0);
                }
            } catch (Throwable e) {
                e.printStackTrace(err);
                throw new IOException(e);
            }
        }
    }

    private static final class Http11Server implements Runnable {

        private static final String HTTP_1_1_RSP_200 = "HTTP/1.1 200 OK\r\n" +
                "Content-Length: %s\r\n\r\n";

        private final ServerSocket serverSocket;
        private final AtomicReference<Socket> socketRef = new AtomicReference<>();
        private volatile boolean stop;
        private final AtomicInteger count = new AtomicInteger();
        private volatile Thread thread;

        Http11Server(final ServerSocket serverSocket) {
            this.serverSocket = serverSocket;
        }

        String serverAuthority() {
            String addr = serverSocket.getInetAddress().getHostAddress();
            if (addr.contains(":")) addr = "[" + addr + "]";
            return addr + ":" + serverSocket.getLocalPort();
        }

        public synchronized void start() {
            if (thread != null) throw new IllegalStateException("Already started");
            thread = Thread.ofPlatform().start(this);
        }

        @Override
        public void run() {
            out.println("Server running at " + serverSocket);
            while (!stop) {
                // accept a connection
                out.println("Server awaiting connection");
                try (Socket socket = serverSocket.accept()) {
                    socketRef.set(socket);
                    out.println("Accepted connection from client " + socket);
                    boolean serve = true;
                    while (!stop && serve && !socket.isClosed()) {
                        serve = serveRequest(socket);
                    }
                } catch (Throwable t) {
                    if (!stop) {
                        t.printStackTrace();
                    }
                    stop();
                }
            }
        }

        private boolean serveRequest(Socket socket) {

            // read request
            final String requestLine;
            final String headers;
            final long contentLength;
            final boolean close;
            try {
                String request = readRequestHeaders(socket);
                int endOfLine = request.indexOf("\r\n");
                if (endOfLine == -1) {
                    if (stop) return stop;
                    throw new IOException("Truncated request line: " + request);
                }
                requestLine = request.substring(0, endOfLine);
                headers = request.substring(requestLine.length() + 2);
                if (!requestLine.contains("/http_1_1/x")) {
                    throw new IOException("Unexpected request: " + requestLine);
                }
                out.println("HEADERS: " + headers);
                contentLength = Stream.of(headers.split("\r\n"))
                        .map(String::trim)
                        .map(s -> s.toLowerCase(Locale.ROOT))
                        .filter(s -> s.startsWith("content-length:"))
                        .map(s -> s.substring("content-length:".length()))
                        .map(String::trim)
                        .mapToLong(Long::parseLong)
                        .findFirst().getAsLong();
                close = Stream.of(headers.split("\r\n"))
                        .map(String::trim)
                        .map(s -> s.toLowerCase(Locale.ROOT))
                        .filter(s -> s.startsWith("connection:"))
                        .map(s -> s.substring("connection:".length()))
                        .map(String::trim)
                        .anyMatch("close"::equalsIgnoreCase);
                if (contentLength != REQUEST.getBytes(StandardCharsets.UTF_8).length) {
                    throw new IOException("Unexpected Content-Length: " + contentLength);
                }
            } catch (Throwable t) {
                if (stop) return false;
                // ignore connections from potential rogue client
                err.println("Ignoring connection/request from client " + socket
                        + " due to exception:");
                t.printStackTrace();
                // close the socket, continue
                return false; // do not stop unless socket is closed
            }
            try {
                InputStream is = socket.getInputStream();
                OutputStream os = socket.getOutputStream();

                ByteArrayOutputStream requestBody = new ByteArrayOutputStream();
                if (count.incrementAndGet() % 2 == 0) {
                    out.println("Now sending 102 response code to client " + socket);
                    os.write(("HTTP/1.1 " + 102 + "\r\n\r\n")
                            .getBytes(StandardCharsets.UTF_8));
                    os.flush();
                }
                out.println("Now waiting for first body request byte from client " + socket);
                // read first
                int c = is.read();
                if (c > -1) requestBody.write(c);
                if (count.get() % 2 == 0) {
                    out.println("Now sending 102 response code to client " + socket);
                    os.write(("HTTP/1.1 " + 102 + "\r\n\r\n")
                            .getBytes(StandardCharsets.UTF_8));
                    os.flush();
                }
                // send 100
                out.println("Now sending 100 response code to client " + socket);
                os.write(("HTTP/1.1 " + 100 + "\r\n\r\n")
                        .getBytes(StandardCharsets.UTF_8));
                os.flush();
                if (count.get() % 2 == 0) {
                    out.println("Now sending 102 response code to client " + socket);
                    os.write(("HTTP/1.1 " + 102 + "\r\n\r\n")
                            .getBytes(StandardCharsets.UTF_8));
                    os.flush();
                    out.println("Now sending 100 response code to client " + socket);
                    os.write(("HTTP/1.1 " + 100 + "\r\n\r\n")
                            .getBytes(StandardCharsets.UTF_8));
                    os.flush();
                }
                while (c != -1 && requestBody.size() != contentLength) {
                    c = is.read();
                    if (c != -1) requestBody.write(c);
                }
                out.println("Now sending 200 response code to client " + socket);
                byte[] rsp = requestBody.toByteArray();
                os.write(HTTP_1_1_RSP_200.formatted(rsp.length)
                        .getBytes(StandardCharsets.UTF_8));
                os.flush();
                out.println("Sent 200 response code to client " + socket);
                os.write(rsp);
                os.flush();
                out.println("Sent " + rsp.length + " response body bytes to client " + socket);
                return !stop && !close;
            } catch (Throwable t) {
                if (!stop) {
                    out.println("Unexpected exception in server: " + t);
                    err.println("Exception in server:");
                    t.printStackTrace();
                }
                return false;
            }
        }

        static String readRequestHeaders(final Socket sock) throws IOException {
            final InputStream is = sock.getInputStream();
            final StringBuilder sb = new StringBuilder();
            while (!sb.toString().endsWith("\r\n\r\n")) {
                final int c = is.read();
                if (c == -1) {
                    return sb.toString();
                }
                sb.append((char)c);
            }
            return sb.toString();
        }

        private static void safeClose(final Closeable socket) {
            try {
                socket.close();
            } catch (Throwable t) {
                // ignore
            }
        }

        void stop() {
            stop = true;
            safeClose(serverSocket);
            Socket s = socketRef.get();
            if (s != null) {
                safeClose(s);
            }
            Thread thread;
            synchronized (this) {
                thread = this.thread;
            }
            if (thread != Thread.currentThread()) {
                thread.interrupt();
                try {
                    thread.join();
                } catch (InterruptedException ie) {
                    Thread.currentThread().interrupt();
                }
            }
        }
    }

}
