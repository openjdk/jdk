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

import jdk.internal.net.http.frame.ErrorFrame;
import jdk.internal.net.http.frame.GoAwayFrame;
import jdk.internal.net.http.frame.HeadersFrame;
import jdk.internal.net.http.frame.Http2Frame;
import jdk.internal.net.http.frame.PushPromiseFrame;
import jdk.internal.net.http.frame.SettingsFrame;
import jdk.internal.net.http.frame.WindowUpdateFrame;
import jdk.test.lib.net.SimpleSSLContext;
import jdk.test.lib.net.URIBuilder;
import org.junit.jupiter.api.AfterAll;
import org.junit.jupiter.api.BeforeAll;
import org.junit.jupiter.params.ParameterizedTest;
import org.junit.jupiter.params.provider.Arguments;
import org.junit.jupiter.params.provider.MethodSource;

import javax.net.ssl.SSLContext;
import javax.net.ssl.SSLParameters;
import javax.net.ssl.SSLServerSocket;
import java.io.IOException;
import java.io.InputStream;
import java.io.OutputStream;
import java.net.Inet4Address;
import java.net.InetSocketAddress;
import java.net.ProtocolException;
import java.net.ServerSocket;
import java.net.Socket;
import java.net.URI;
import java.net.http.HttpClient;
import java.net.http.HttpRequest;
import java.net.http.HttpResponse;
import java.net.http.HttpResponse.BodyHandlers;
import java.nio.ByteBuffer;
import java.time.Duration;
import java.time.Instant;
import java.util.ArrayList;
import java.util.List;
import java.util.concurrent.CompletableFuture;
import java.util.concurrent.CompletionException;
import java.util.concurrent.ExecutorService;
import java.util.concurrent.Executors;
import java.util.concurrent.TimeUnit;
import java.util.function.Function;
import java.util.stream.Stream;

import static java.net.http.HttpClient.Builder.NO_PROXY;
import static java.net.http.HttpClient.Version.HTTP_2;
import static org.junit.jupiter.api.Assertions.*;

/*
 * @test
 * @bug 8398325
 * @summary Verifies that if the HttpClient receives an illegal frame on an HTTP/2 connection,
 *          then the HttpClient responds with a GOAWAY frame and terminates the connection.
 * @library /test/lib
 * @build jdk.test.lib.net.SimpleSSLContext jdk.test.lib.RandomFactory jdk.test.lib.net.URIBuilder
 * @comment An arbitrary high value for idle connection timeout to prevent idle
 *          connection management from closing the HTTP/2 connection
 * @run junit/othervm -Djdk.httpclient.keepalive.timeout.h2=36000
 *                    -Djdk.internal.httpclient.debug=true
 *                    ${test.main.class}
 */
class ProtocolErrorTest {

    private static final String REQUEST_PATH =
            "/" + ProtocolErrorTest.class.getSimpleName();

    private static final SSLContext sslCtx = SimpleSSLContext.findSSLContext();
    private static final ExecutorService executor = Executors.newCachedThreadPool();
    private static HttpClient client;
    private static MinimalH2OnlyServer server;
    private static CompletableFuture<Integer> lastGoAwayError;

    @BeforeAll
    static void beforeAll() throws Exception {
        client = HttpClient.newBuilder().proxy(NO_PROXY).sslContext(sslCtx).build();
        server = new MinimalH2OnlyServer();
        System.err.println("server listening at " + server.getServerAddress());
        executor.submit(server);
    }

    @AfterAll
    static void afterAll() throws Exception {
        System.err.println("stopping server " + server.getServerAddress());
        closeQuietly(server);
        closeQuietly(client);
        executor.shutdownNow();
    }

    private static void closeQuietly(final AutoCloseable closeable) {
        if (closeable == null) {
            return;
        }
        try {
            closeable.close();
        } catch (Throwable t) {
            System.err.println("ignoring exception: " + t + " that occurred during closing "
                    + closeable);
        }
    }

    public static Stream<Arguments> testConnectionTermination() {
        return Stream.of(
                Arguments.of(new byte[]{0, 0, 1, //length
                                HeadersFrame.TYPE, //type
                                HeadersFrame.END_HEADERS | HeadersFrame.END_STREAM, //flags
                                0, 0, 0, 0, // stream ID
                                (byte) 0x88 // :status:200
                        }, "zero streamId for HeadersFrame",
                        ErrorFrame.PROTOCOL_ERROR),
                Arguments.of(new byte[]{0, 0, 1, //length
                                HeadersFrame.TYPE, //type
                                HeadersFrame.END_HEADERS | HeadersFrame.END_STREAM, //flags
                                0, 0, 0, 3, // stream ID
                                (byte) 0x88 // :status:200
                        }, "received a frame for a non existing streamid(3) >= nextid(3)",
                        ErrorFrame.PROTOCOL_ERROR),
                Arguments.of(new byte[]{0, 0, 1, //length
                                HeadersFrame.TYPE, //type
                                HeadersFrame.END_HEADERS | HeadersFrame.END_STREAM, //flags
                                0, 0, 0, 2, // stream ID
                                (byte) 0x88 // :status:200
                        }, "received a frame for a non existing streamid(2) >= nextid(2)",
                        ErrorFrame.PROTOCOL_ERROR),
                Arguments.of(new byte[]{0, 0, 8, //length
                                PushPromiseFrame.TYPE, //type
                                HeadersFrame.END_HEADERS, //flags
                                0, 0, 0, 1, // stream ID
                                0, 0, 0, 3, // promised stream ID
                                (byte) 0x81, // :authority:
                                (byte) 0x82, // :method:GET
                                (byte) 0x84, // :path:/
                                (byte) 0x87 // :scheme:https
                        }, "Received PUSH_PROMISE for stream 3",
                        ErrorFrame.PROTOCOL_ERROR),

                // the following test assumes that the HttpClient won't validate the authority.
                // If it does, the test needs to be updated to expect an additional
                // RESET_STREAM frame before GOAWAY.
                Arguments.of(new byte[]{0, 0, 10, //length
                                PushPromiseFrame.TYPE, //type
                                HeadersFrame.END_HEADERS, //flags
                                0, 0, 0, 1, // stream ID
                                0, 0, 0, 4, // promised stream ID
                                1, 1, 'x', // :authority: x
                                (byte) 0x82, // :method:GET
                                (byte) 0x84, // :path:/
                                (byte) 0x87, // :scheme:https
                        //second frame:
                                0, 0, 8, //length
                                PushPromiseFrame.TYPE, //type
                                HeadersFrame.END_HEADERS, //flags
                                0, 0, 0, 1, // stream ID
                                0, 0, 0, 2, // promised stream ID
                                (byte) 0x81, // :authority:
                                (byte) 0x82, // :method:GET
                                (byte) 0x84, // :path:/
                                (byte) 0x87, // :scheme:https
                        }, "Unexpected stream identifier: 2 < 6",
                        ErrorFrame.PROTOCOL_ERROR)
        );
    }

    /*
     * Issues a "https" HTTP/2 request; the server responds with the given malformed frame.
     * Expects the request to fail.
     * Verifies:
     * - the exception message
     * - the GOAWAY frame received on the server side
     * - connection closure on the server side
     */
    @ParameterizedTest
    @MethodSource
    void testConnectionTermination(byte[] badFrame, String message, int errorCode)
            throws Exception {

        final InetSocketAddress serverAddr = server.getServerAddress();
        final URI reqURI = URIBuilder.newBuilder()
                .scheme("https")
                .host(serverAddr.getAddress())
                .port(serverAddr.getPort())
                .path(REQUEST_PATH)
                .build();
        server.setBadFrame(badFrame);
        lastGoAwayError = new CompletableFuture<>();
        final HttpRequest req = HttpRequest.newBuilder().version(HTTP_2).uri(reqURI).build();
        System.err.println("issuing request: " + req);
        CompletionException ex = assertThrows(CompletionException.class,
                () -> client.sendAsync(req,
                        BodyHandlers.ofString(),
                        new HttpResponse.PushPromiseHandler<String>() {
                            @Override
                            public void applyPushPromise(
                                    HttpRequest initiatingRequest,
                                    HttpRequest pushPromiseRequest,
                                    Function<HttpResponse.BodyHandler<String>,
                                            CompletableFuture<HttpResponse<String>>> acceptor) {
                                acceptor.apply(BodyHandlers.ofString());
                            }
                        }).join());
        Throwable ex2 = ex.getCause();
        assertInstanceOf(ProtocolException.class, ex2, ex2.toString());
        assertEquals(message, ex2.getMessage());
        // the future is only completed after the connection is closed
        int code = lastGoAwayError.get(10, TimeUnit.SECONDS);
        assertEquals(errorCode, code);
    }

    /*
     * The test requires sending frames that are not allowed by the HTTP/2 protocol.
     * So we read/write HTTP/2 protocol messages directly over a
     * ServerSocket/Socket pair, instead of using the HTTP servers in the test library.
     * This server only support "https" and negotiates "h2" protocol during the TLS handshake.
     */
    private static final class MinimalH2OnlyServer implements Runnable, AutoCloseable {
        private final ServerSocket serverSocket;
        private volatile boolean stop;
        private byte[] badFrame;

        private MinimalH2OnlyServer() throws IOException {
            // create the SSLServerSocket
            final SSLServerSocket ss = (SSLServerSocket) sslCtx.getServerSocketFactory()
                    .createServerSocket(0, 0, Inet4Address.getLoopbackAddress());
            // configure "h2" ALPN on the server socket
            final SSLParameters sslParams = new SSLParameters();
            sslParams.setApplicationProtocols(new String[]{"h2"});
            ss.setSSLParameters(sslParams);

            this.serverSocket = ss;
        }

        private InetSocketAddress getServerAddress() {
            return (InetSocketAddress) this.serverSocket.getLocalSocketAddress();
        }

        @Override
        public void run() {
            try {
                doRun();
            } catch (Throwable t) {
                if (!stop) {
                    System.err.println("Exception occurred in server " + t);
                    t.printStackTrace();
                }
            }
        }

        // accept socket connections and process them
        private void doRun() throws IOException {
            while (!stop) {
                final Socket socket = serverSocket.accept();
                System.err.println("accepted connection from " + socket);
                // submit for processing the request
                executor.submit(new Handler(socket, badFrame));
            }
        }

        @Override
        public void close() throws IOException {
            this.stop = true;
            this.serverSocket.close();
        }

        public void setBadFrame(byte[] badFrame) {
            this.badFrame = badFrame;
        }
    }

    // Processes the data on a single HTTP/2 socket connection
    private static final class Handler implements Runnable {
        // number of bytes that are taken by the (common) Length and Type fields of
        // a HTTP/2 frame
        private static final int SIZE_OF_LENGTH_AND_TYPE_FIELDS = 9;
        // empty SETTINGS frame
        private static final byte[] SERVER_SETTINGS_FRAME = new byte[]{0, 0, 0, 0x04,
                0, 0, 0, 0, 0};
        // SETTINGS frame ACKing the receipt of a SETTINGS frame from the client
        private static final byte[] ACK_CLIENT_SETTINGS_FRAME = new byte[]{0, 0, 0, 0x04, 0x01,
                0, 0, 0, 0};

        private final Socket socket;
        private final String logId;
        private final byte[] badFrame;

        private Handler(final Socket socket, byte[] badFrame) {
            this.socket = socket;
            this.logId = "local=" + socket.getLocalSocketAddress()
                    + ", remote=" + socket.getRemoteSocketAddress();
            this.badFrame = badFrame;
        }

        private void log(final String msg) {
            System.err.println("[" + this.logId + "] " + msg);
            System.out.println("[" + this.logId + "] " + msg);
        }

        @Override
        public void run() {
            try {
                handleSocketConnection();
            } catch (Throwable t) {
                // either an unexpected connection or something went wrong with the
                // HTTP/2 request issued in this test. just log it; the test
                // doesn't rely on this exception to be propagated to notice any failures.
                log("ignoring exception " + t + " that occurred when handling" +
                        " connection from: " + socket);
                t.printStackTrace();
                lastGoAwayError.completeExceptionally(t);
            }
        }

        /*
         * Establish the HTTP/2 connection, wait for a request, send the `badFrame`,
         * wait for a GOAWAY and connection closure.
         */
        private void handleSocketConnection() throws IOException {
            // read the HTTP/2 client preface
            readClientPreface();
            log("received client preface");
            // next read the client SETTINGS and send the corresponding SETTINGS ACK.
            // then send the server's SETTINGS and wait for a SETTINGS ACK from the client.
            final List<byte[]> allRecvdFrames = exchangeConnectionSettings();
            log("completed exchanging SETTINGS frames between client and server");
            // now read the HTTP/2 request's HEADERS frame
            waitForRequest(allRecvdFrames);
            log("received HTTP/2 request");

            sendBadFrame();
            log("sent a bad frame");

            int code = waitForGoAway();
            log("received goAway code " + code);

            waitForEOF();
            lastGoAwayError.complete(code);
        }

        private void readClientPreface() throws IOException {
            final byte[] preface = socket.getInputStream().readNBytes(24);
            if (preface.length != 24) {
                throw new IOException("Not a HTTP/2 client preface, received only "
                        + preface.length + " bytes");
            }
        }

        private List<byte[]> exchangeConnectionSettings() throws IOException {
            final List<byte[]> allRcvdFrames = new ArrayList<>();
            // read the SETTINGS frame from the client
            final byte[] settingsFrame = expectFrame(socket.getInputStream(), SettingsFrame.TYPE);
            allRcvdFrames.add(settingsFrame);
            log("received SETTINGS frame");

            final OutputStream out = socket.getOutputStream();
            // send the SETTINGS ACK
            out.write(ACK_CLIENT_SETTINGS_FRAME);
            out.flush();
            // respond with server SETTINGS
            out.write(SERVER_SETTINGS_FRAME);
            out.flush();
            // expect the client to send the SETTINGS ACK frame
            final List<byte[]> moreFrames = waitForSettingsAckFrame();
            allRcvdFrames.addAll(moreFrames);
            return allRcvdFrames;
        }

        private List<byte[]> waitForSettingsAckFrame() throws IOException {
            log("accumulating frames till a SETTINGS ACK frame is received");
            final List<byte[]> recvdFrames = new ArrayList<>();
            int recvdFrameType = -1;
            byte[] frame;
            do {
                frame = readHTTP2Frame(socket.getInputStream());
                // keep track of received frames
                recvdFrames.add(frame);
                recvdFrameType = frameType(frame);
                log("received frame type " + recvdFrameType
                        + " (" + Http2Frame.asString(recvdFrameType) + ")");
            } while (recvdFrameType != SettingsFrame.TYPE);
            // received the SETTINGS frame, verify it has the ACK bit set
            final boolean ackBitSet = ((frame[4] & 0x01) == 1);
            if (!ackBitSet) {
                throw new IOException("ACK bit not set on SETTINGS frame from " + socket);
            }
            // return all the received frames
            return recvdFrames;
        }

        private void waitForRequest(final List<byte[]> alreadyRcvdFrames)
                throws IOException {
            byte[] headersFrame = findHeadersFrame(alreadyRcvdFrames);
            if (headersFrame == null) {
                // no HEADERS frame have been read so far, expect it to arrive
                expectFrame(socket.getInputStream(), HeadersFrame.TYPE);
            }
        }

        private int waitForGoAway() throws IOException {
            ByteBuffer frame = ByteBuffer.wrap(expectFrame(socket.getInputStream(), GoAwayFrame.TYPE));
            if (frame.remaining() < 17) {
                throw new ProtocolException("GOAWAY frame too short: "+frame.remaining());
            }
            // return error code
            return frame.getInt(13);
        }

        private static byte[] findHeadersFrame(final List<byte[]> frames) {
            for (final byte[] frame : frames) {
                final int frameType = frameType(frame);
                if (frameType == HeadersFrame.TYPE) {
                    return frame; // found
                }
            }
            return null; // no HEADERS frame found
        }

        private static byte[] expectFrame(final InputStream in, final int expectedFrameType)
                throws IOException {
            do {
                final byte[] frame = readHTTP2Frame(in);
                final int frameType = frameType(frame);
                if (frameType == WindowUpdateFrame.TYPE && expectedFrameType == HeadersFrame.TYPE) {
                    // skip this frame
                    continue;
                }
                if (frameType != expectedFrameType) {
                    throw new IOException("unexpected frame, got type " + frameType
                            + ", expected " + expectedFrameType);
                }
                return frame;
            } while (true);
        }

        private static byte[] readHTTP2Frame(final InputStream in)
                throws IOException {
            final byte[] header = in.readNBytes(SIZE_OF_LENGTH_AND_TYPE_FIELDS);
            if (header.length != SIZE_OF_LENGTH_AND_TYPE_FIELDS) {
                throw new IOException("Incomplete HTTP/2 frame header, received only "
                        + header.length + " bytes, expected "
                        + SIZE_OF_LENGTH_AND_TYPE_FIELDS + " bytes");
            }
            // 3 bytes of Length field that represent the payload length
            final int payloadLength = ((header[0] & 0xFF) << 16)
                    | ((header[1] & 0xFF) << 8)
                    | (header[2] & 0xFF);
            final byte[] payload = in.readNBytes(payloadLength);
            if (payload.length != payloadLength) {
                throw new IOException("Incomplete HTTP/2 frame payload, received only "
                        + payload.length + " bytes, expected " + payloadLength + " bytes");
            }
            final byte[] frame = new byte[header.length + payload.length];
            System.arraycopy(header, 0, frame, 0, header.length);
            System.arraycopy(payload, 0, frame, header.length, payload.length);
            return frame;
        }

        private void sendBadFrame() throws IOException {
            final OutputStream out = socket.getOutputStream();
            out.write(badFrame);
            out.flush();
        }

        private void waitForEOF() throws IOException {
            log("waiting to receive EOF");
            final Instant start = Instant.now();
            this.socket.getInputStream().readAllBytes();
            // let the test know that the connection has been terminated
            final Instant end = Instant.now();
            log("took " + Duration.between(start, end) + " to reach EOF");
        }

        private static int frameType(final byte[] frame) {
            assert frame.length >= 4 : "expected at least 4 bytes, but found only " + frame.length;
            return frame[3];
        }
    }
}
