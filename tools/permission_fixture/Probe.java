package com.appcloner.parity;

import android.Manifest.permission;
import android.app.Activity;
import android.app.PictureInPictureParams;
import android.content.Intent;
import android.content.res.Configuration;
import android.graphics.PixelFormat;
import android.net.Uri;
import android.os.Bundle;
import android.provider.Settings;
import android.util.Log;
import android.view.*;
import android.widget.*;
import java.io.*;
import java.net.*;
import java.security.KeyStore;
import java.security.cert.CertificateFactory;
import javax.net.ssl.*;

/** Isolated emulator probe. No external hosts, accounts or sensor recordings. */
public final class Probe extends Activity {
    private TextView result;
    private Button overlay;
    private boolean destroyed;
    private void report(String message) {
        Log.i("ParityLab", message);
        if (!destroyed) result.setText(message);
    }
    private void add(LinearLayout panel, String label, Runnable action) {
        Button button = new Button(this);
        button.setText(label);
        button.setAllCaps(false);
        button.setOnClickListener(v -> {
            try { action.run(); } catch (RuntimeException e) { report(label + ":" + e.getClass().getSimpleName()); }
        });
        panel.addView(button);
    }
    @Override public void onCreate(Bundle state) {
        super.onCreate(state);
        LinearLayout root = new LinearLayout(this);
        root.setOrientation(LinearLayout.VERTICAL);
        result = new TextView(this);
        root.addView(result);
        ScrollView scroll = new ScrollView(this);
        root.addView(scroll, new LinearLayout.LayoutParams(-1, 0, 1));
        LinearLayout panel = new LinearLayout(this);
        panel.setOrientation(LinearLayout.VERTICAL);
        scroll.addView(panel);
        add(panel, "Local network", () -> new Thread(this::network).start());
        add(panel, "Private file", this::file);
        add(panel, "Picture in picture", () -> enterPictureInPictureMode(new PictureInPictureParams.Builder().build()));
        add(panel, "Location", () -> requestPermissions(new String[]{permission.ACCESS_FINE_LOCATION,
            permission.ACCESS_COARSE_LOCATION}, 1));
        add(panel, "Start GPS", () -> {
            if (checkSelfPermission(permission.ACCESS_FINE_LOCATION) != 0) { report("gps:denied"); return; }
            startForegroundService(new Intent(this, LocationProbe.class));
        });
        add(panel, "Stop GPS", () -> stopService(new Intent(this, LocationProbe.class)));
        add(panel, "Overlay", this::showOverlay);
        add(panel, "Camera", () -> requestPermissions(new String[]{permission.CAMERA}, 2));
        add(panel, "Microphone", () -> requestPermissions(new String[]{permission.RECORD_AUDIO}, 3));
        if (android.os.Build.VERSION.SDK_INT >= 33) {
            add(panel, "Notification", () -> requestPermissions(new String[]{permission.POST_NOTIFICATIONS}, 4));
        }
        add(panel, "App settings", () -> startActivity(new Intent(Settings.ACTION_APPLICATION_DETAILS_SETTINGS,
            Uri.parse("package:" + getPackageName()))));
        add(root, "Bottom control", () -> report("bottom:ok"));
        setContentView(root);
    }
    @Override public void onResume() {
        super.onResume();
        if (overlay != null && !Settings.canDrawOverlays(this)) removeOverlay();
        View decor = getWindow().getDecorView();
        decor.postDelayed(() -> {
            if (!destroyed) Log.i("ParityLab", "height=" + decor.getHeight() + " bottom=" + decor.getPaddingBottom());
        }, 500);
    }
    @Override public void onRequestPermissionsResult(int code, String[] names, int[] grants) {
        super.onRequestPermissionsResult(code, names, grants);
        for (int i = 0; i < grants.length; ++i) report(names[i] + (grants[i] == 0 ? ":allowed" : ":denied"));
    }
    @Override public void onPictureInPictureModeChanged(boolean pip, Configuration config) {
        super.onPictureInPictureModeChanged(pip, config);
        report("pip:" + pip);
    }
    private void file() {
        File f = new File(getCacheDir(), "probe");
        try {
            try (OutputStream out = new FileOutputStream(f)) { out.write(71); }
            try (InputStream in = new FileInputStream(f)) { report(in.read() == 71 && in.read() == -1 ? "file:ok" : "file:bad"); }
        } catch (IOException e) { report("file:error"); }
        finally { if (f.exists() && !f.delete()) report("file:cleanup-error"); }
    }
    private void network() {
        for (String protocol : new String[]{"http", "https"}) {
            HttpURLConnection connection = null;
            try {
                URL url = new URL(protocol, "127.0.0.1", protocol.equals("http") ? 18781 : 18782, "/probe");
                connection = (HttpURLConnection) url.openConnection(Proxy.NO_PROXY);
                connection.setInstanceFollowRedirects(false);
                connection.setConnectTimeout(3000);
                connection.setReadTimeout(3000);
                if (connection instanceof HttpsURLConnection) {
                    KeyStore store = KeyStore.getInstance(KeyStore.getDefaultType());
                    store.load(null, null);
                    try (InputStream cert = getAssets().open("local.crt")) {
                        store.setCertificateEntry("local", CertificateFactory.getInstance("X.509").generateCertificate(cert));
                    }
                    TrustManagerFactory trust = TrustManagerFactory.getInstance(TrustManagerFactory.getDefaultAlgorithm());
                    trust.init(store);
                    SSLContext tls = SSLContext.getInstance("TLS");
                    tls.init(null, trust.getTrustManagers(), null);
                    ((HttpsURLConnection) connection).setSSLSocketFactory(tls.getSocketFactory());
                }
                try (InputStream in = connection.getInputStream()) {
                    if (connection.getResponseCode() != 200 || in.read() != 71 || in.read() != -1) throw new IOException();
                }
                runOnUiThread(() -> report(protocol + ":ok"));
            } catch (Exception e) { runOnUiThread(() -> report(protocol + ":" + e.getClass().getSimpleName())); }
            finally { if (connection != null) connection.disconnect(); }
        }
    }
    private void showOverlay() {
        if (!Settings.canDrawOverlays(this)) {
            report("overlay:denied");
            startActivity(new Intent(Settings.ACTION_MANAGE_OVERLAY_PERMISSION, Uri.parse("package:" + getPackageName())));
            return;
        }
        if (overlay != null) return;
        WindowManager.LayoutParams p = new WindowManager.LayoutParams(360, 160,
            WindowManager.LayoutParams.TYPE_APPLICATION_OVERLAY, WindowManager.LayoutParams.FLAG_NOT_FOCUSABLE, PixelFormat.TRANSLUCENT);
        Button button = new Button(this);
        button.setText("Close probe");
        button.setOnClickListener(v -> removeOverlay());
        button.setOnTouchListener(new View.OnTouchListener() {
            float startX, startY;
            int x, y;
            @Override public boolean onTouch(View v, MotionEvent e) {
                if (e.getAction() == MotionEvent.ACTION_DOWN) {
                    startX = e.getRawX(); startY = e.getRawY(); x = p.x; y = p.y;
                } else if (e.getAction() == MotionEvent.ACTION_MOVE) {
                    p.x = x + Math.round(e.getRawX() - startX); p.y = y + Math.round(e.getRawY() - startY);
                    getWindowManager().updateViewLayout(v, p);
                } else if (e.getAction() == MotionEvent.ACTION_UP) {
                    if (x == p.x && y == p.y) v.performClick(); else report("overlay:moved");
                }
                return true;
            }
        });
        getWindowManager().addView(button, p);
        overlay = button;
        report("overlay:shown");
    }
    private void removeOverlay() {
        if (overlay != null) { getWindowManager().removeViewImmediate(overlay); overlay = null; report("overlay:closed"); }
    }
    @Override public void onDestroy() {
        destroyed = true;
        removeOverlay();
        super.onDestroy();
    }
}
