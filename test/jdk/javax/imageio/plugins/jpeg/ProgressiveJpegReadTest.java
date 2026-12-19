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
 * @bug 8374659
 * @summary Tests that progressively decoded JPGs render like baseline JPGs.
 */

import javax.imageio.IIOImage;
import javax.imageio.ImageIO;
import javax.imageio.ImageReader;
import javax.imageio.ImageWriteParam;
import javax.imageio.ImageWriter;
import javax.imageio.event.IIOReadUpdateListener;
import javax.imageio.stream.ImageInputStream;
import javax.imageio.stream.ImageOutputStream;
import java.awt.Color;
import java.awt.Graphics2D;
import java.awt.image.BufferedImage;
import java.io.ByteArrayInputStream;
import java.io.ByteArrayOutputStream;
import java.util.Iterator;
import java.util.Random;

public class ProgressiveJpegReadTest {

    public static void main(String[] args) throws Exception {
        // In JDK-8374659: we changed the code path used to decode progressive
        // JPEGs. If it has IIOReadUpdateListener then it takes a more complex
        // (and slower) path that iterates over different images as we read the
        // file. Otherwise the reader skips straight to the end of the file to
        // save time.

        // This test makes sure that no matter which path we take: our final
        // BufferedImage has the correct pixels.

        byte[] normalImage = createImageData(false);

        // read the image back, so our baseline expectation accounts for
        // lossiness:
        BufferedImage baselineRead = read(normalImage, false);

        byte[] progressiveImage = createImageData(true);
        BufferedImage actualResult_noListener =
                read(progressiveImage, false);
        BufferedImage actualResult_withListener =
                read(progressiveImage, true);

        assertEquals(baselineRead, actualResult_noListener);
        assertEquals(baselineRead, actualResult_withListener);
    }

    /**
     * Create a sample image stored as a JPG
     *
     * @return the byte representation of the JPG image.
     */
    private static byte[] createImageData(boolean progressiveEncoding)
            throws Exception {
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

            if (!progressiveEncoding) {
                param.setProgressiveMode(ImageWriteParam.MODE_DISABLED);
            } else {
                // this is named weirdly: MODE_DEFAULT is actually not
                // the default. DISABLED is the default.
                param.setProgressiveMode(ImageWriteParam.MODE_DEFAULT);
            }

            try (ImageOutputStream iio =
                         ImageIO.createImageOutputStream(out)) {
                writer.setOutput(iio);
                writer.write(null, new IIOImage(bi, null, null), param);
            } finally {
                writer.dispose();
            }

            return out.toByteArray();
        }
    }

    private static BufferedImage read(byte[] file, boolean addListener)
            throws Exception {
        try (ImageInputStream iis = ImageIO.createImageInputStream(
                new ByteArrayInputStream(file))) {
            Iterator<ImageReader> readers = ImageIO.getImageReaders(iis);
            ImageReader reader = readers.next();
            try {
                reader.setInput(iis, true, true);
                if (addListener) {
                    reader.addIIOReadUpdateListener(
                            new IIOReadUpdateAdapter());
                }
                return reader.read(0);
            } finally {
                reader.dispose();
            }
        }
    }

    private static void assertEquals(BufferedImage bi1, BufferedImage bi2) {
        if (bi1.getWidth() != bi2.getWidth()) {
            throw new RuntimeException(bi1.getWidth() + " != " +
                    bi2.getWidth());
        }
        if (bi1.getHeight() != bi2.getHeight()) {
            throw new RuntimeException(bi1.getHeight() + " != " +
                    bi2.getHeight());
        }
        for (int y = 0; y < bi1.getHeight(); y++) {
            for (int x = 0; x < bi1.getWidth(); x++) {
                int argb1 = bi1.getRGB(x, y);
                int argb2 = bi2.getRGB(x, y);
                if (argb1 != argb2) {
                    throw new RuntimeException("(" + x + ", " + y +
                            ") fails; expected 0x" +
                            Integer.toUnsignedString(argb1, 16) +
                            ", actual = 0x" +
                            Integer.toUnsignedString(argb2, 16));
                }
            }
        }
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
