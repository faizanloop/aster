// SPDX-License-Identifier: GPL-2.0-only
package aster;

import java.io.Closeable;
import java.io.DataInputStream;
import java.io.File;
import java.io.FileInputStream;
import java.io.FileOutputStream;
import java.io.IOException;

/** 32-bit RGB surface for a Java program started with preview. */
public final class Canvas implements Closeable {
    public static final int WIDTH = 480, HEIGHT = 272;
    public static final int IDLE = 0, KEY = 1, CLICK = 2;
    public static final int SHIFT = 1, CONTROL = 2, ALT = 4;
    public static final int SMALL = 0, BODY = 1, BOLD = 2, LABEL = 3;
    public static final int HEADING = 4, TITLE = 5, MONO = 6, CODE = 7;

    private final byte[] pixels = new byte[WIDTH * HEIGHT * 4];
    private final byte[] record = new byte[20];
    private final byte[] glyphs;
    private final DataInputStream in;
    private final FileOutputStream out;
    private boolean closed;
    public int key, modifiers, x, y;

    public Canvas() throws IOException {
        File file = new File("/lib/aster-fonts.bin");
        glyphs = new byte[(int) file.length()];
        DataInputStream data = new DataInputStream(new FileInputStream(file));
        try {
            data.readFully(glyphs);
        } finally {
            data.close();
        }
        in = new DataInputStream(new FileInputStream("/dev/aster"));
        try {
            out = new FileOutputStream("/dev/aster");
        } catch (IOException error) {
            in.close();
            throw error;
        }
    }

    public void close() throws IOException {
        if (closed) return;
        closed = true;
        try {
            out.close();
        } finally {
            in.close();
        }
    }

    private static int value(byte[] data, int i) {
        return (data[i] & 255) | ((data[i+1] & 255) << 8)
             | ((data[i+2] & 255) << 16) | (data[i+3] << 24);
    }

    private void set(int p, int color) {
        pixels[p] = (byte) color;
        pixels[p+1] = (byte) (color >> 8);
        pixels[p+2] = (byte) (color >> 16);
    }

    public void pixel(int x, int y, int color) {
        if (x >= 0 && x < WIDTH && y >= 0 && y < HEIGHT) {
            set((y * WIDTH + x) * 4, color);
        }
    }

    public void clear(int color) {
        rect(0, 0, WIDTH, HEIGHT, color);
    }

    public void rect(int x, int y, int w, int h, int color) {
        if (w <= 0 || h <= 0 || x >= WIDTH || y >= HEIGHT) return;
        int end = (int) Math.min(WIDTH, (long)x + w);
        int bottom = (int) Math.min(HEIGHT, (long)y + h);
        x = Math.max(0, x);
        y = Math.max(0, y);
        if (end <= x || bottom <= y) return;
        // Build one scanline, then copy it through the VM's arraycopy.
        int offset = (y * WIDTH + x) * 4;
        int count = (end - x) * 4;
        set(offset, color);
        for (int n = 4; n < count; n *= 2) {
            System.arraycopy(pixels, offset, pixels, offset+n, Math.min(n, count-n));
        }
        for (int j = y+1; j < bottom; j++) {
            System.arraycopy(pixels, offset, pixels, (j * WIDTH + x) * 4, count);
        }
    }

    public void circle(int x, int y, int r, int color) {
        if (r < 0) return;
        for (int j = 0; j < HEIGHT; j++) {
            long dy = (long)j - y;
            long remain = (long)r*r - dy*dy;
            if (remain < 0) continue;
            int dx = (int)Math.sqrt(remain);
            int left = (int)Math.max(0, (long)x - dx);
            int right = (int)Math.min(WIDTH-1, (long)x + dx);
            if (left <= right) rect(left, j, right-left+1, 1, color);
        }
    }

    public int text(int x, int y, String text, int color, int font) {
        for (int k = 0; k < text.length() && x < WIDTH; k++) {
            int ch = text.charAt(k);
            if (ch < 32 || ch > 126) ch = '?';
            int g = ((font & 7)*95 + ch - 32)*8;
            int off = value(glyphs, g);
            int gx = x + glyphs[g+4], gy = y + glyphs[g+5];
            int w = glyphs[g+6], h = glyphs[g+7];
            for (int j = 0; j < h; j++) {
                if (gy + j < 0 || gy + j >= HEIGHT) continue;
                for (int i = 0; i < w; i++) {
                    if (gx + i < 0 || gx + i >= WIDTH) continue;
                    int bit = j*w + i, pair = glyphs[off + 1 + bit/2] & 255;
                    int a = ((bit & 1) == 0 ? pair >> 4 : pair & 15) * 17;
                    if (a == 0) continue;
                    int p = ((gy+j)*WIDTH + gx+i)*4;
                    if (a == 255) set(p, color);
                    else {
                        int old = value(pixels,p), u = 256-a;
                        int rb = ((old & 0xff00ff)*u + (color & 0xff00ff)*a) & 0xff00ff00;
                        int green = ((old & 0xff00)*u + (color & 0xff00)*a) & 0xff0000;
                        set(p, (rb|green) >>> 8);
                    }
                }
            }
            x += glyphs[off] & 255;
        }
        return x;
    }

    public void present() throws IOException {
        out.write(pixels);
        out.flush();
    }

    /** Update key, modifiers, x and y, then return KEY, CLICK or IDLE. */
    public int nextEvent() throws IOException {
        in.readFully(record);
        key = value(record, 4);
        modifiers = value(record, 8);
        x = value(record, 12);
        y = value(record, 16);
        return value(record, 0);
    }
}
