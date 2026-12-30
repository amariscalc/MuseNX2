// MuseNX2 — SPDX-License-Identifier: MIT
package com.amariscalc.musenx2.bridge;

import java.io.DataInputStream;
import java.io.IOException;

/** The app's Link.java with a pipe where Android's Bluetooth would be: interop.py puts a made-up phone at the other end. */
public final class LinkProbe {
    private static synchronized void out(char kind, byte[] d) {
        System.out.write(kind);
        System.out.write(d.length);
        System.out.write(d.length >> 8);
        System.out.write(d, 0, d.length);
        System.out.flush();
    }

    public static void main(String[] a) throws Exception {
        final Link link = new Link(a[0], Integer.parseInt(a[1]));
        if (!link.connect()) return;
        Thread t = new Thread() {
            @Override public void run() {
                try {
                    DataInputStream in = new DataInputStream(System.in);
                    for (byte[] h = new byte[3];;) {
                        in.readFully(h);
                        byte[] d = new byte[(h[1] & 255) | (h[2] & 255) << 8];
                        in.readFully(d);
                        link.send((char) h[0], d);
                    }
                } catch (IOException e) {
                    link.stop();
                }
            }
        };
        t.setDaemon(true);
        t.start();
        link.serve(new Link.Listener() {
            @Override public void name(String n) { out('A', n.getBytes()); }
            @Override public void notifyPhone(byte[] d) { out('N', d); }
            @Override public void disconnectPhone() { out('X', new byte[0]); }
            @Override public void paired() { out('P', new byte[0]); }
        });
    }
}
