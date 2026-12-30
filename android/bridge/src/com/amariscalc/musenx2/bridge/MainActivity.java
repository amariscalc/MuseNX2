// MuseNX2 — SPDX-License-Identifier: MIT
package com.amariscalc.musenx2.bridge;

import android.app.Activity;
import android.content.Context;
import android.content.Intent;
import android.content.SharedPreferences;
import android.content.pm.PackageManager;
import android.bluetooth.BluetoothAdapter;
import android.graphics.Color;
import android.graphics.Typeface;
import android.net.wifi.WifiManager;
import android.os.Build;
import android.os.Bundle;
import android.view.Gravity;
import android.view.View;
import android.view.WindowManager;
import android.widget.Button;
import android.widget.LinearLayout;
import android.widget.ScrollView;
import android.widget.TextView;
import java.io.IOException;

/** One screen: the code, a button, and what is going on. It works while it is open, and it is needed once. */
public final class MainActivity extends Activity {
    private static final String CONNECT = "android.permission.BLUETOOTH_CONNECT", ADVERTISE = "android.permission.BLUETOOTH_ADVERTISE";
    private SharedPreferences kept;
    private TextView state, code;
    private Button go;
    private Radio radio;
    private Worker worker;

    @Override protected void onCreate(Bundle saved) {
        super.onCreate(saved);
        kept = getSharedPreferences("bridge", MODE_PRIVATE);
        if (!Link.isCode(kept.getString("code", null))) kept.edit().putString("code", Link.newCode()).commit();
        getWindow().addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON);
        LinearLayout box = new LinearLayout(this);
        box.setOrientation(LinearLayout.VERTICAL);
        int pad = dp(24);
        box.setPadding(pad, dp(56), pad, pad);
        text(box, R.string.title, 28, 0xFFEAF1FF, true);
        text(box, R.string.what, 16, 0xFF9FB0CC, false);
        text(box, R.string.code_title, 14, 0xFF6EE7C8, true);
        code = text(box, 0, 27, 0xFFFFFFFF, true);
        code.setTypeface(Typeface.MONOSPACE, Typeface.BOLD);
        code.setText(Link.show(kept.getString("code", "")));
        text(box, R.string.code_help, 15, 0xFF9FB0CC, false);
        go = button(box, R.string.start, 0xFF6EE7C8, 0xFF04121A);
        go.setOnClickListener(new View.OnClickListener() {
            @Override public void onClick(View v) {
                if (worker == null) begin();
                else end(R.string.stopped);
            }
        });
        state = text(box, R.string.ready, 17, 0xFFEAF1FF, false);
        text(box, R.string.other_phone, 15, 0xFFFFC857, false);
        button(box, R.string.new_code, 0xFF141D33, 0xFFEAF1FF).setOnClickListener(new View.OnClickListener() {
            @Override public void onClick(View v) {
                end(R.string.ready);
                kept.edit().putString("code", Link.newCode()).commit();
                code.setText(Link.show(kept.getString("code", "")));
            }
        });
        ScrollView scroll = new ScrollView(this);
        scroll.setBackgroundColor(0xFF0A1020);
        scroll.addView(box);
        setContentView(scroll);
    }

    private int dp(int v) { return Math.round(v * getResources().getDisplayMetrics().density); }

    private TextView text(LinearLayout box, int what, int size, int color, boolean bold) {
        TextView t = new TextView(this);
        if (what != 0) t.setText(what);
        t.setTextSize(size);
        t.setTextColor(color);
        if (bold) t.setTypeface(Typeface.DEFAULT, Typeface.BOLD);
        t.setPadding(0, dp(8), 0, dp(8));
        box.addView(t);
        return t;
    }

    private Button button(LinearLayout box, int what, int back, int ink) {
        Button b = new Button(this);
        b.setText(what);
        b.setAllCaps(false);
        b.setTextSize(18);
        b.setTextColor(ink);
        b.setBackgroundColor(back);
        b.setGravity(Gravity.CENTER);
        LinearLayout.LayoutParams p = new LinearLayout.LayoutParams(LinearLayout.LayoutParams.MATCH_PARENT, dp(56));
        p.setMargins(0, dp(14), 0, dp(14));
        box.addView(b, p);
        return b;
    }

    private boolean allowed() {
        return Build.VERSION.SDK_INT < 31 || (checkSelfPermission(CONNECT) == PackageManager.PERMISSION_GRANTED && checkSelfPermission(ADVERTISE) == PackageManager.PERMISSION_GRANTED);
    }

    private void begin() {
        if (!allowed()) {
            requestPermissions(new String[] {CONNECT, ADVERTISE}, 1);
            return;
        }
        radio = new Radio(this, kept, heard);
        if (!radio.there()) {
            state.setText(R.string.no_peripheral);
            return;
        }
        if (!radio.on()) {
            startActivityForResult(new Intent(BluetoothAdapter.ACTION_REQUEST_ENABLE), 2);
            return;
        }
        radio.restore();
        worker = new Worker(new Link(kept.getString("code", ""), Link.FIND));
        worker.start();
        go.setText(R.string.stop);
        state.setText(R.string.looking);
    }

    @Override public void onRequestPermissionsResult(int request, String[] names, int[] results) {
        if (allowed()) begin();
        else state.setText(R.string.no_permission);
    }

    @Override protected void onActivityResult(int request, int result, Intent data) {
        if (request == 2 && result == RESULT_OK) begin();
    }

    private void end(int why) {
        Worker w = worker;
        worker = null;
        if (w != null) w.link.stop();
        go.setText(R.string.start);
        state.setText(why);
    }

    @Override protected void onDestroy() {
        end(R.string.stopped);
        super.onDestroy();
    }

    private void tell(final Worker from, final int what, final Object... with) {
        runOnUiThread(new Runnable() {
            @Override public void run() {
                if (worker == from && from != null) state.setText(getString(what, with));
            }
        });
    }

    private final Radio.Listener heard = new Radio.Listener() {
        private byte[] two(int v) { return new byte[] {(byte) v, (byte) (v >> 8)}; }
        private void pass(char kind, byte[] data) {
            Worker w = worker;
            try {
                if (w != null) w.out.put(new Object[] {kind, data});
            } catch (InterruptedException e) {
                Thread.currentThread().interrupt();
            }
        }
        @Override public void phone(boolean connected, int mtu) {
            pass(connected ? 'C' : 'D', connected ? two(mtu) : new byte[0]);
            Worker w = worker;
            if (w != null && !w.paired) tell(w, connected ? R.string.phone_here : R.string.phone_gone);
        }
        @Override public void mtu(int mtu) { pass('M', two(mtu)); }
        @Override public void written(byte[] data) { pass('W', data); }
        @Override public void announcing(String name) { tell(worker, R.string.announcing, name); }
        @Override public void failed(int text, int number) { tell(worker, text, number); }
    };

    /** The network, out of the screen's thread: this one listens to the console, and its helper speaks to it. */
    private final class Worker extends Thread implements Link.Listener {
        final Link link;
        final java.util.concurrent.LinkedBlockingQueue<Object[]> out = new java.util.concurrent.LinkedBlockingQueue<>();
        volatile boolean paired;

        Worker(Link link) {
            super("console");
            this.link = link;
        }

        @Override public void run() {
            WifiManager wifi = (WifiManager) getApplicationContext().getSystemService(Context.WIFI_SERVICE);
            WifiManager.MulticastLock lock = wifi.createMulticastLock("musenx2");  // without it some phones do not hear broadcasts
            lock.acquire();
            Thread speaks = new Thread("speaks") {
                @Override public void run() {
                    try {
                        for (;;) {
                            Object[] m = out.take();
                            link.send((Character) m[0], (byte[]) m[1]);
                        }
                    } catch (InterruptedException | IOException e) {
                        // It is over.
                    }
                }
            };
            try {
                if (!link.connect()) return;
                tell(this, R.string.console_here);
                link.send('S', ("android " + Build.VERSION.RELEASE + "|0|" + android.os.SystemClock.elapsedRealtime() / 1000 + "|" + Runtime.getRuntime().maxMemory() + "|brief").getBytes("UTF-8"));
                speaks.start();
                link.serve(this);
            } catch (IOException e) {
                tell(this, R.string.lost);
            } finally {
                speaks.interrupt();
                radio.close();
                lock.release();
                final boolean good = paired;
                runOnUiThread(new Runnable() {
                    @Override public void run() {
                        if (worker == Worker.this) end(good ? R.string.paired : R.string.lost);
                    }
                });
            }
        }

        @Override public void name(String name) { radio.open(name); }
        @Override public void notifyPhone(byte[] data) { radio.send(data); }
        @Override public void disconnectPhone() {
            try {
                Thread.sleep(300);  // what was sent gets there first
            } catch (InterruptedException e) {
                return;
            }
            radio.disconnect();
        }
        @Override public void paired() {
            paired = true;
            tell(this, R.string.paired);
        }
    }
}
