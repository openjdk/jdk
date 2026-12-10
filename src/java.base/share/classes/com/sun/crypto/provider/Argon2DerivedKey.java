/*
 * Copyright (c) 2026, Oracle and/or its affiliates. All rights reserved.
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

package com.sun.crypto.provider;

import java.io.IOException;
import java.io.InvalidObjectException;
import java.io.NotSerializableException;
import java.io.ObjectOutputStream;
import java.io.ObjectStreamException;
import java.lang.ref.Cleaner;
import java.lang.ref.Reference;
import java.security.MessageDigest;
import java.util.Arrays;
import java.util.Locale;
import javax.crypto.SecretKey;
import javax.crypto.spec.Argon2ParameterSpec;

import jdk.internal.ref.CleanerFactory;

/**
 * This class represents a secret key derived using Argon2.
 *
 * @since 29
 */
public final class Argon2DerivedKey implements SecretKey {

    @java.io.Serial
    private static final long serialVersionUID = 724953279128L;

    private final String algo;
    private final byte[] key;
    private final transient Cleaner.Cleanable cleaner;
    private boolean destroyed;

    // for including Argon2 parameters in toString() method
    private final String info;

    // need to keep the same hash value post-destruction
    private final int hashCode;

    /**
     * Create an Argon2 derived secret key using the supplied arguments.
     *
     * @param type the Argon2 variant
     * @param spec the Argon2 parameters used
     * @param key the derived key bytes
     * @param algo the algorithm for the derived key
     */
    Argon2DerivedKey(String type, Argon2ParameterSpec spec,
            byte[] key, String algo) {
        this.algo = algo;
        this.key = key; // internally derived, no need to clone
        this.hashCode = Arrays.hashCode(this.key) ^
                canonicalAlgorithm(algo).toLowerCase(Locale.ENGLISH).hashCode();
        final byte[] k = key;
        this.cleaner = CleanerFactory.cleaner().register(this,
                () -> {
                   Arrays.fill(k, (byte) 0x00);
                });
        this.info = String.format("%s key derived using %s with params = %s",
                algo, type, spec.toString());
    }

    @Override
    public synchronized byte[] getEncoded() {
        if (destroyed) {
            throw new IllegalStateException("key destroyed");
        }
        try {
            // Return a copy of the key, rather than a reference,
            // so that the key data cannot be modified from outside
            return key.clone();
        } finally {
            // prevent this from being cleaned for the above block
            Reference.reachabilityFence(this);
        }
    }

    @Override
    public String getAlgorithm() {
        return algo;
    }

    @Override
    public String getFormat() {
        return "RAW";
    }

    /**
     * Calculates a hash code value for the object.
     * Objects that are equal will also have the same hashcode.
     */
    @Override
    public int hashCode() {
        return hashCode;
    }

    @Override
    public boolean equals(Object obj) {
        if (this == obj) {
            return true;
        }

        if (!(obj instanceof SecretKey that)) {
            return false;
        }

        if (isDestroyed() || that.isDestroyed()) {
            throw new IllegalStateException("key destroyed");
        }

        if (!canonicalAlgorithm(algo).equalsIgnoreCase(
                canonicalAlgorithm(that.getAlgorithm()))) {
            return false;
        }

        byte[] thisKey = this.getEncoded();
        try {
            byte[] thatKey = that.getEncoded();
            try {
                return MessageDigest.isEqual(thisKey, thatKey);
            } finally {
                if (thatKey != null) {
                    Arrays.fill(thatKey, (byte)0);
                }
            }
        } finally {
            // thisKey can't be null
            Arrays.fill(thisKey, (byte)0);
            Reference.reachabilityFence(this);
        }
    }

    private static String canonicalAlgorithm(String algorithm) {
        return algorithm.equalsIgnoreCase("TripleDES")
                ? "DESede" : algorithm;
    }

    @Override
    public String toString() {
        return info;
    }

    @Override
    public synchronized void destroy() {
        if (!destroyed) {
            cleaner.clean();
            destroyed = true;
        }
    }

    @Override
    public synchronized boolean isDestroyed() {
        return destroyed;
    }

    /**
     * Rejects deserialization of this type, including input from
     * externally supplied or manually constructed serialization streams.
     *
     * @param s the deserialization stream
     * @throws java.io.InvalidObjectException always
     */
    @java.io.Serial
    private void readObject(java.io.ObjectInputStream s)
            throws IOException, ClassNotFoundException {
        throw new InvalidObjectException(getClass().getName() +
                " cannot be deserialized");
    }

    /**
     * Rejects deserialization when no class data is available for this type.
     *
     * @throws java.io.InvalidObjectException always
     */
    @java.io.Serial
    private void readObjectNoData() throws ObjectStreamException {
        throw new InvalidObjectException(getClass().getName() +
                " cannot be deserialized");
    }

    /**
     * Rejects serialization of this type.
     *
     * @param out the serialization stream
     * @throws java.io.NotSerializableException always
     */
    @java.io.Serial
    private void writeObject(ObjectOutputStream out) throws IOException {
        throw new NotSerializableException(getClass().getName());
    }
}
