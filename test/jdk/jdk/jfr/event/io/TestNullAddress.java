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

package jdk.jfr.event.io;

import java.net.InetAddress;
import java.net.InetSocketAddress;
import java.net.ServerSocket;
import java.net.Socket;
import java.net.SocketAddress;

import jdk.jfr.Recording;
import jdk.jfr.consumer.RecordedEvent;

import jdk.test.lib.Asserts;
import jdk.test.lib.jfr.Events;

/*
 * @test
 * @bug 8398423
 * @summary test socket read/write events when address is null
 * @requires vm.flagless
 * @requires vm.hasJFR
 * @library /test/lib
 * @run main/othervm jdk.jfr.event.io.TestNullAddress
 */
public class TestNullAddress {
    private static class NullAddressSocket extends Socket {
        @Override
        public InetAddress getInetAddress() {
            return null;
        }

        @Override
        public SocketAddress getRemoteSocketAddress() {
            // Return an address that is unresolved, so getAddress() returns null
            return InetSocketAddress.createUnresolved("unresolv.able", 42);
        }
    }

    public static void main(String... args) throws Exception {
        InetAddress loopback = InetAddress.getLoopbackAddress();
        try (Recording r = new Recording()) {
            r.enable("jdk.SocketRead").withoutThreshold();
            r.enable("jdk.SocketWrite").withoutThreshold();
            r.start();
            try (var server = new ServerSocket()) {
                server.bind(new InetSocketAddress(loopback, 0));
                try (var client = new NullAddressSocket()) {
                    client.connect(new InetSocketAddress(loopback, server.getLocalPort()));
                    try (var serverSocket = server.accept()) {
                        client.getOutputStream().write(1);
                        int value1 = serverSocket.getInputStream().read();
                        Asserts.assertEquals(value1, 1);
                        serverSocket.getOutputStream().write(2);
                        int value2 = client.getInputStream().read();
                        Asserts.assertEquals(value2, 2);
                    }
                }
            }
            r.stop();
            int readEvents = 0;
            int readNullAddress = 0;
            int writeEvents = 0;
            int writeNullAddress = 0;
            for (RecordedEvent event : Events.fromRecording(r)) {
                String name = event.getEventType().getName();
                String address = event.getString("address");
                if (name.equals("jdk.SocketWrite")) {
                    writeEvents++;
                    if (address == null) {
                        writeNullAddress++;
                    }
                }
                if (name.equals("jdk.SocketRead")) {
                    readEvents++;
                    if (address == null) {
                        readNullAddress++;
                    }
                }
            }
            Asserts.assertEquals(readEvents, 2, "Unexpected number of socket read events");
            Asserts.assertEquals(writeEvents, 2, "Unexpected number of socket write events");
            Asserts.assertEquals(readNullAddress, 1, "Unexpected socket read events with null addresses");
            Asserts.assertEquals(writeNullAddress, 1, "Unexpected socket write events with null addresses");
        }
    }
}
