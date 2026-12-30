// MuseNX2 — SPDX-License-Identifier: MIT
package com.amariscalc.musenx2.bridge;

import java.io.DataInputStream;
import java.io.EOFException;
import java.io.IOException;
import java.net.DatagramPacket;
import java.net.DatagramSocket;
import java.net.InetSocketAddress;
import java.net.Socket;
import java.net.SocketTimeoutException;
import java.nio.charset.StandardCharsets;
import java.security.GeneralSecurityException;
import java.security.MessageDigest;
import java.security.SecureRandom;
import java.util.Arrays;
import javax.crypto.Mac;
import javax.crypto.spec.SecretKeySpec;

/** The bridge's side of source/muse/setup_radio.h: it finds the console that has its code, and each proves it to the other. No Android here. */
final class Link {
    static final int FIND = 39521;
    private static final String LETTERS = "ABCDEFGHJKLMNPQRSTUVWXYZ23456789";
    private static final int MOST = 4096;

    interface Listener {
        void name(String name);        // what to announce
        void notifyPhone(byte[] data);
        void disconnectPhone();
        void paired();
    }

    private final byte[] key;
    private final int port;
    private volatile boolean stopped;
    private DatagramSocket finder;
    private Socket console;

    Link(String code, int port) {
        this.port = port;
        key = sha256(("MuseNX2 bridge v2|" + code).getBytes(StandardCharsets.US_ASCII));
    }

    static String newCode() {
        SecureRandom random = new SecureRandom();
        StringBuilder s = new StringBuilder();
        for (int i = 0; i < 16; i++) s.append(LETTERS.charAt(random.nextInt(LETTERS.length())));
        return s.toString();
    }

    static boolean isCode(String s) {
        if (s == null || s.length() != 16) return false;
        for (char c : s.toCharArray()) if (LETTERS.indexOf(c) < 0) return false;
        return true;
    }

    static String show(String code) {
        return code.substring(0, 4) + "-" + code.substring(4, 8) + "-" + code.substring(8, 12) + "-" + code.substring(12);
    }

    private static byte[] sha256(byte[] b) {
        try {
            return MessageDigest.getInstance("SHA-256").digest(b);
        } catch (GeneralSecurityException e) {
            throw new IllegalStateException(e);
        }
    }

    private byte[] proof(String who, byte[] a, byte[] b) {
        try {
            Mac mac = Mac.getInstance("HmacSHA256");
            mac.init(new SecretKeySpec(key, "HmacSHA256"));
            mac.update(who.getBytes(StandardCharsets.US_ASCII));
            mac.update(a);
            return mac.doFinal(b);
        } catch (GeneralSecurityException e) {
            throw new IllegalStateException(e);
        }
    }

    /** Waits for the console, as long as it takes. False: stop() was called. */
    boolean connect() throws IOException {
        DatagramSocket u = new DatagramSocket(null);
        synchronized (this) {
            finder = u;
        }
        try {
            u.setReuseAddress(true);
            u.bind(new InetSocketAddress(port));
            u.setSoTimeout(1000);
            byte[] m = new byte[80];
            while (!stopped) {
                DatagramPacket p = new DatagramPacket(m, m.length);
                try {
                    u.receive(p);
                } catch (SocketTimeoutException e) {
                    continue;
                }
                byte[] said = Arrays.copyOf(m, p.getLength());
                if (said.length != 59 || !Arrays.equals(Arrays.copyOf(said, 9), "MNX2FIND2".getBytes(StandardCharsets.US_ASCII))) continue;
                byte[] theirs = Arrays.copyOfRange(said, 9, 25), at = Arrays.copyOfRange(said, 25, 27);
                if (!MessageDigest.isEqual(proof("find", theirs, at), Arrays.copyOfRange(said, 27, 59))) continue;
                Socket s = new Socket();
                synchronized (this) {
                    if (stopped) break;
                    console = s;
                }
                try {
                    s.connect(new InetSocketAddress(p.getAddress(), (at[0] & 255) | (at[1] & 255) << 8), 5000);
                    s.setTcpNoDelay(true);
                    s.setSoTimeout(5000);
                    byte[] ours = new byte[16];
                    new SecureRandom().nextBytes(ours);
                    byte[] hello = new byte[59];
                    System.arraycopy("MNX2BRIDGE2".getBytes(StandardCharsets.US_ASCII), 0, hello, 0, 11);
                    System.arraycopy(ours, 0, hello, 11, 16);
                    System.arraycopy(proof("bridge", theirs, ours), 0, hello, 27, 32);
                    send('H', hello);
                    DataInputStream in = new DataInputStream(s.getInputStream());
                    byte[] head = new byte[3], got = new byte[32];
                    in.readFully(head);
                    if (head[0] == 'K' && head[1] == 32 && head[2] == 0) {
                        in.readFully(got);
                        if (MessageDigest.isEqual(got, proof("console", ours, theirs))) {
                            s.setSoTimeout(0);
                            s.setKeepAlive(true);
                            return true;
                        }
                    }
                } catch (IOException e) {
                    if (stopped) break;
                }
                s.close();
            }
            return false;
        } finally {
            u.close();
        }
    }

    /** Passes on what the console says until it closes. */
    void serve(Listener l) throws IOException {
        DataInputStream in = new DataInputStream(console.getInputStream());
        byte[] head = new byte[3];
        try {
            while (!stopped) {
                in.readFully(head);
                int size = (head[1] & 255) | (head[2] & 255) << 8;
                if (size > MOST) throw new IOException("a message that is too long");
                byte[] data = new byte[size];
                in.readFully(data);
                if (head[0] == 'A') l.name(new String(data, StandardCharsets.UTF_8));
                else if (head[0] == 'N') l.notifyPhone(data);
                else if (head[0] == 'X') l.disconnectPhone();
                else if (head[0] == 'P') l.paired();
            }
        } catch (EOFException e) {
            // It has closed the pairing.
        } finally {
            console.close();
        }
    }

    void send(char kind, byte[] data) throws IOException {
        byte[] m = new byte[3 + data.length];
        m[0] = (byte) kind;
        m[1] = (byte) data.length;
        m[2] = (byte) (data.length >> 8);
        System.arraycopy(data, 0, m, 3, data.length);
        Socket s = console;
        if (s == null) throw new IOException("no console");
        synchronized (s) {
            s.getOutputStream().write(m);
        }
    }

    synchronized void stop() {
        stopped = true;
        if (finder != null) finder.close();
        try {
            if (console != null) console.close();
        } catch (IOException e) {
            // It was closed.
        }
    }
}
