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
package org.openjdk.bench.javax.imageio.plugins.jpeg;

import org.openjdk.jmh.annotations.Benchmark;
import org.openjdk.jmh.annotations.BenchmarkMode;
import org.openjdk.jmh.annotations.Fork;
import org.openjdk.jmh.annotations.Measurement;
import org.openjdk.jmh.annotations.Mode;
import org.openjdk.jmh.annotations.OutputTimeUnit;
import org.openjdk.jmh.annotations.Scope;
import org.openjdk.jmh.annotations.Setup;
import org.openjdk.jmh.annotations.State;
import org.openjdk.jmh.annotations.Warmup;
import org.openjdk.jmh.infra.Blackhole;

import javax.imageio.IIOImage;
import javax.imageio.ImageIO;
import javax.imageio.ImageReader;
import javax.imageio.ImageWriter;
import javax.imageio.ImageWriteParam;
import javax.imageio.event.IIOReadProgressListener;
import javax.imageio.event.IIOReadUpdateListener;
import javax.imageio.stream.ImageInputStream;
import javax.imageio.stream.ImageOutputStream;
import java.awt.Color;
import java.awt.Graphics2D;
import java.awt.Image;
import java.awt.Toolkit;
import java.awt.image.BufferedImage;
import java.awt.image.ColorModel;
import java.awt.image.ImageConsumer;
import java.io.ByteArrayInputStream;
import java.io.ByteArrayOutputStream;
import java.util.Hashtable;
import java.util.Iterator;
import java.util.Random;
import java.util.concurrent.CompletableFuture;
import java.util.concurrent.TimeUnit;

/**
 * Measure the time it takes to decode a progressive JPG using ImageIO and
 * ImageConsumer.
 * <p>
 * The presence of a IIOReadUpdateListener on the ImageReader is expected to
 * make reading several times slower. All other cases are expected to perform
 * at a similar rate.
 */
@BenchmarkMode(Mode.AverageTime)
@OutputTimeUnit(TimeUnit.MILLISECONDS)
@Warmup(iterations = 5, time = 1)
@Measurement(iterations = 5, time = 20)
@Fork(3)
@State(Scope.Thread)
public class ProgressiveJpegRead {

    byte[] progressiveJPG;

    @Setup
    public void setup() throws Exception {
        progressiveJPG = createImageData();
    }

    @Benchmark
    public void measureImageIO_noListeners(Blackhole bh) throws Exception {
        measureImageIO(bh, false, false);
    }

    @Benchmark
    public void measureImageIO_withProgressListener(Blackhole bh)
            throws Exception {
        measureImageIO(bh, true, false);
    }

    @Benchmark
    public void measureImageIO_withUpdateListener(Blackhole bh)
            throws Exception {
        measureImageIO(bh, false, true);
    }

    private void measureImageIO(Blackhole bh, boolean addProgressListener,
                                boolean addUpdateListener) throws Exception {
        try (ImageInputStream iis = ImageIO.createImageInputStream(
                new ByteArrayInputStream(progressiveJPG))) {
            Iterator<ImageReader> readers = ImageIO.getImageReaders(iis);
            ImageReader reader = readers.next();
            try {
                reader.setInput(iis, true, true);
                if (addProgressListener) {
                    reader.addIIOReadProgressListener(
                            new IIOReadProgressAdapter());
                }
                if (addUpdateListener) {
                    reader.addIIOReadUpdateListener(
                            new IIOReadUpdateAdapter());
                }
                BufferedImage bi = reader.read(0);
                bi.flush();
                bh.consume(bi);
            } finally {
                reader.dispose();
            }
        }
    }

    @Benchmark
    public void measureImageConsumer(Blackhole bh) throws Exception {
        Image img = Toolkit.getDefaultToolkit().createImage(progressiveJPG);
        BufferedImage bi = createBufferedImage(img);
        bi.flush();
        bh.consume(bi);
    }

    private BufferedImage createBufferedImage(Image img) throws Exception {
        CompletableFuture<BufferedImage> future = new CompletableFuture<>();
        img.getSource().startProduction(new ImageConsumer() {
            int imageWidth, imageHeight;
            BufferedImage bi;

            @Override
            public void setDimensions(int width, int height) {
                imageWidth = width;
                imageHeight = height;
            }

            @Override
            public void setProperties(Hashtable<?, ?> props) {
                // intentionally empty
            }

            @Override
            public void setColorModel(ColorModel model) {
                // intentionally empty
            }

            @Override
            public void setHints(int hintflags) {
                // intentionally empty
            }

            @Override
            public void setPixels(int x, int y, int w, int h, ColorModel model,
                                  byte[] pixels, int off, int scansize) {
                throw new UnsupportedOperationException();
            }

            @Override
            public void setPixels(int x, int y, int w, int h, ColorModel model,
                                  int[] pixels, int off, int scansize) {
                if (bi == null) {
                    bi = new BufferedImage(imageWidth, imageHeight,
                            BufferedImage.TYPE_INT_RGB);
                }
                if (w != imageWidth || !model.equals(bi.getColorModel())) {
                    throw new UnsupportedOperationException();
                }
                if (off != 0) {
                    int[] array = new int[w * h];
                    System.arraycopy(pixels, off, array, 0, array.length);
                    pixels = array;
                }
                bi.getRaster().setDataElements(x, y, w, h, pixels);
            }

            @Override
            public void imageComplete(int status) {
                future.complete(bi);
            }
        });

        return future.get();
    }

    /**
     * Create a large sample image stored as a JPG
     *
     * @return the byte representation of the JPG image.
     */
    private static byte[] createImageData() throws Exception {
        BufferedImage bi = new BufferedImage(500, 500,
                BufferedImage.TYPE_INT_RGB);
        Random r = new Random(0);
        Graphics2D g = bi.createGraphics();
        for (int a = 0; a < 20000; a++) {
            g.setColor(new Color(r.nextInt(0xffffff)));
            int radius = 10 + r.nextInt(90);
            g.fillOval(r.nextInt(bi.getWidth()), r.nextInt(bi.getHeight()),
                    radius, radius);
        }
        g.dispose();

        try (ByteArrayOutputStream out = new ByteArrayOutputStream()) {
            ImageWriter writer =
                    ImageIO.getImageWritersByFormatName("jpg").next();
            ImageWriteParam param = writer.getDefaultWriteParam();

            param.setProgressiveMode(ImageWriteParam.MODE_DEFAULT);

            try(ImageOutputStream iio =  ImageIO.createImageOutputStream(out)) {
                writer.setOutput(iio);
                writer.write(null, new IIOImage(bi, null, null), param);
            } finally {
                writer.dispose();
            }

            return out.toByteArray();
        }
    }

    private static class IIOReadProgressAdapter
            implements IIOReadProgressListener {

        @Override
        public void sequenceStarted(ImageReader source, int minIndex) {}

        @Override
        public void sequenceComplete(ImageReader source) {}

        @Override
        public void imageStarted(ImageReader source, int imageIndex) {}

        @Override
        public void imageProgress(ImageReader source, float percentageDone) {}

        @Override
        public void imageComplete(ImageReader source) {}

        @Override
        public void thumbnailStarted(ImageReader source, int imageIndex,
                                     int thumbnailIndex) {}

        @Override
        public void thumbnailProgress(ImageReader source,
                                      float percentageDone) {}

        @Override
        public void thumbnailComplete(ImageReader source) {}

        @Override
        public void readAborted(ImageReader source) {}
    }

    private static class IIOReadUpdateAdapter
            implements IIOReadUpdateListener {

        @Override
        public void passStarted(ImageReader source, BufferedImage theImage,
                                int pass, int minPass, int maxPass, int minX,
                                int minY, int periodX, int periodY,
                                int[] bands) {}

        @Override
        public void imageUpdate(ImageReader source, BufferedImage theImage,
                                int minX, int minY, int width, int height,
                                int periodX, int periodY, int[] bands) {}

        @Override
        public void passComplete(ImageReader source, BufferedImage theImage) {}

        @Override
        public void thumbnailPassStarted(ImageReader source,
                                         BufferedImage theThumbnail, int pass,
                                         int minPass, int maxPass, int minX,
                                         int minY, int periodX, int periodY,
                                         int[] bands) {}

        @Override
        public void thumbnailUpdate(ImageReader source,
                                    BufferedImage theThumbnail, int minX,
                                    int minY, int width, int height,
                                    int periodX, int periodY, int[] bands) {}

        @Override
        public void thumbnailPassComplete(ImageReader source,
                                          BufferedImage theThumbnail) {}
    }
}