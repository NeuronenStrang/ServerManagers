package de.einmess.app;

import android.app.Activity;
import android.content.Intent;
import android.net.ConnectivityManager;
import android.net.Network;
import android.net.NetworkCapabilities;
import android.net.NetworkRequest;
import android.net.Uri;
import android.net.nsd.NsdManager;
import android.net.nsd.NsdServiceInfo;
import android.os.Bundle;
import android.provider.Settings;
import android.util.SparseArray;
import android.webkit.JavascriptInterface;
import android.webkit.WebResourceRequest;
import android.webkit.WebSettings;
import android.webkit.WebView;
import android.webkit.WebViewClient;
import java.io.ByteArrayOutputStream;
import java.io.IOException;
import java.io.InputStream;
import java.io.OutputStream;
import java.net.HttpURLConnection;
import java.net.InetAddress;
import java.net.URL;
import java.nio.charset.StandardCharsets;
import java.security.MessageDigest;
import java.util.ArrayDeque;
import java.util.concurrent.ExecutorService;
import java.util.concurrent.Executors;
import org.json.JSONObject;

/** Hülle um die Oberfläche in assets/index.html: Netzwerk, Gerätesuche und Dateien. */
public class MainActivity extends Activity {
    private static final String START = "file:///android_asset/index.html";
    private static final int PICK = 1, SAVE = 2;
    private static final int MAX_BYTES = 1 << 20;

    private WebView web;
    private final ExecutorService pool = Executors.newFixedThreadPool(6);
    private ConnectivityManager connectivity;
    private volatile Network wifi;
    private NsdManager nsd;
    private NsdManager.DiscoveryListener discovery;
    private final ArrayDeque<NsdServiceInfo> toResolve = new ArrayDeque<>();
    private boolean resolving;
    private int fileCall;
    private String fileText;

    @Override
    protected void onCreate(Bundle saved) {
        super.onCreate(saved);
        web = new WebView(this);
        web.setBackgroundColor(getColor(R.color.background));
        WebSettings s = web.getSettings();
        s.setJavaScriptEnabled(true);
        s.setDomStorageEnabled(true);
        s.setTextZoom((int) (100 * getResources().getConfiguration().fontScale));
        web.setWebViewClient(new WebViewClient() {
            @Override
            public boolean shouldOverrideUrlLoading(WebView v, WebResourceRequest r) {
                return true;   // nur die mitgelieferte Seite, nie fremde Inhalte
            }
        });
        web.addJavascriptInterface(new Bridge(), "Native");
        setContentView(web);

        // Das eigene WLAN des Verstärkers hat kein Internet. Android würde Anfragen sonst über Mobilfunk schicken.
        connectivity = getSystemService(ConnectivityManager.class);
        connectivity.requestNetwork(new NetworkRequest.Builder()
                .addTransportType(NetworkCapabilities.TRANSPORT_WIFI)
                .removeCapability(NetworkCapabilities.NET_CAPABILITY_INTERNET).build(), networkCallback);
        nsd = getSystemService(NsdManager.class);
        web.loadUrl(START);
    }

    private final ConnectivityManager.NetworkCallback networkCallback = new ConnectivityManager.NetworkCallback() {
        @Override public void onAvailable(Network n) { wifi = n; }
        @Override public void onLost(Network n) { if (n.equals(wifi)) wifi = null; }
    };

    @Override protected void onStop() { super.onStop(); stopDiscovery(); }

    @Override
    protected void onDestroy() {
        connectivity.unregisterNetworkCallback(networkCallback);
        pool.shutdownNow();
        web.destroy();
        web = null;
        super.onDestroy();
    }

    @Override
    public void onBackPressed() {
        web.evaluateJavascript("window.__back && window.__back()", r -> { if (!"true".equals(r)) finish(); });
    }

    private void js(String code) {
        runOnUiThread(() -> { if (web != null) web.evaluateJavascript(code, null); });
    }
    private void reply(int id, int status, String body) {
        js("__cb(" + id + "," + status + "," + JSONObject.quote(body) + ")");
    }

    // ------------------------------------------------------------ Gerätesuche
    private void startDiscovery() {
        if (discovery != null) return;
        discovery = new NsdManager.DiscoveryListener() {
            @Override public void onServiceFound(NsdServiceInfo i) { runOnUiThread(() -> { toResolve.add(i); resolveNext(); }); }
            @Override public void onServiceLost(NsdServiceInfo i) { }
            @Override public void onDiscoveryStarted(String t) { }
            @Override public void onDiscoveryStopped(String t) { }
            @Override public void onStartDiscoveryFailed(String t, int e) { runOnUiThread(() -> discovery = null); }
            @Override public void onStopDiscoveryFailed(String t, int e) { }
        };
        nsd.discoverServices("_einmess._tcp", NsdManager.PROTOCOL_DNS_SD, discovery);
    }
    private void stopDiscovery() {
        if (discovery == null) return;
        try { nsd.stopServiceDiscovery(discovery); } catch (IllegalArgumentException ignored) { /* war schon beendet */ }
        discovery = null;
    }
    /** Ältere Android-Versionen lösen immer nur einen Dienst gleichzeitig auf. */
    private void resolveNext() {
        if (resolving || toResolve.isEmpty()) return;
        resolving = true;
        nsd.resolveService(toResolve.poll(), new NsdManager.ResolveListener() {
            @Override public void onResolveFailed(NsdServiceInfo i, int e) { done(); }
            @Override public void onServiceResolved(NsdServiceInfo i) {
                InetAddress a = i.getHost();
                if (a instanceof java.net.Inet4Address) js("__found({host:" + JSONObject.quote(a.getHostAddress()) + "})");
                done();
            }
            private void done() { runOnUiThread(() -> { resolving = false; resolveNext(); }); }
        });
    }

    // ------------------------------------------------------------ Netzwerk
    private HttpURLConnection open(String url, String code) throws IOException {
        URL u = new URL(url);
        if (!"http".equals(u.getProtocol())) throw new IOException("Nur http");
        Network n = wifi;
        HttpURLConnection c = (HttpURLConnection) (n != null ? n.openConnection(u) : u.openConnection());
        c.setConnectTimeout(3000);
        c.setReadTimeout(6000);
        c.setInstanceFollowRedirects(false);
        c.setUseCaches(false);
        if (!code.isEmpty()) c.setRequestProperty("X-Code", code);
        return c;
    }
    private static byte[] read(InputStream in, int max) throws IOException {
        if (in == null) return new byte[0];
        ByteArrayOutputStream o = new ByteArrayOutputStream();
        byte[] b = new byte[8192];
        for (int n; (n = in.read(b)) > 0; ) {
            if (o.size() + n > max) throw new IOException("Zu groß");
            o.write(b, 0, n);
        }
        return o.toByteArray();
    }
    private void finishCall(int id, HttpURLConnection c) throws IOException {
        int status = c.getResponseCode();
        reply(id, status, new String(read(status < 400 ? c.getInputStream() : c.getErrorStream(), MAX_BYTES), StandardCharsets.UTF_8));
    }

    private class Bridge {
        @JavascriptInterface
        public void http(int id, String method, String url, String code, String body) {
            pool.execute(() -> {
                HttpURLConnection c = null;
                try {
                    c = open(url, code);
                    c.setRequestMethod(method);
                    if ("POST".equals(method)) {
                        byte[] b = body.getBytes(StandardCharsets.UTF_8);
                        c.setDoOutput(true);
                        c.setRequestProperty("Content-Type", "text/plain; charset=utf-8");
                        c.setFixedLengthStreamingMode(b.length);
                        try (OutputStream o = c.getOutputStream()) { o.write(b); }
                    }
                    finishCall(id, c);
                } catch (Exception e) {
                    reply(id, 0, "");
                } finally {
                    if (c != null) c.disconnect();
                }
            });
        }

        @JavascriptInterface
        public void discover() { runOnUiThread(MainActivity.this::startDiscovery); }

        @JavascriptInterface
        public void openWifi() { runOnUiThread(() -> startActivity(new Intent(Settings.ACTION_WIFI_SETTINGS))); }

        @JavascriptInterface
        public String firmware() {
            try { return new String(read(getAssets().open("firmware.txt"), 100), StandardCharsets.UTF_8).trim(); }
            catch (IOException e) { return ""; }
        }

        /** Überträgt die mitgelieferte Firmware. */
        @JavascriptInterface
        public void update(int id, String url, String code) {
            pool.execute(() -> {
                HttpURLConnection c = null;
                try {
                    byte[] fw = read(getAssets().open("firmware.bin"), 4 << 20);
                    StringBuilder md5 = new StringBuilder();
                    for (byte b : MessageDigest.getInstance("MD5").digest(fw)) md5.append(String.format("%02x", b));
                    String mark = "----einmess7d1f4c";
                    byte[] head = ("--" + mark + "\r\nContent-Disposition: form-data; name=\"f\"; filename=\"firmware.bin\"\r\n"
                            + "Content-Type: application/octet-stream\r\n\r\n").getBytes(StandardCharsets.US_ASCII);
                    byte[] tail = ("\r\n--" + mark + "--\r\n").getBytes(StandardCharsets.US_ASCII);
                    c = open(url + "?md5=" + md5, code);
                    c.setReadTimeout(30000);
                    c.setRequestMethod("POST");
                    c.setDoOutput(true);
                    c.setRequestProperty("Content-Type", "multipart/form-data; boundary=" + mark);
                    c.setFixedLengthStreamingMode(head.length + fw.length + tail.length);
                    try (OutputStream o = c.getOutputStream()) {
                        o.write(head);
                        for (int i = 0; i < fw.length; i += 16384) {
                            o.write(fw, i, Math.min(16384, fw.length - i));
                            js("__progress(" + id + "," + (float) i / fw.length + ")");
                        }
                        o.write(tail);
                    }
                    finishCall(id, c);
                } catch (Exception e) {
                    reply(id, 0, "");
                } finally {
                    if (c != null) c.disconnect();
                }
            });
        }

        @JavascriptInterface
        public void pickText(int id) {
            runOnUiThread(() -> file(id, null, new Intent(Intent.ACTION_OPEN_DOCUMENT).setType("*/*"), PICK));
        }

        @JavascriptInterface
        public void saveText(int id, String name, String text) {
            runOnUiThread(() -> file(id, text, new Intent(Intent.ACTION_CREATE_DOCUMENT).setType("text/csv").putExtra(Intent.EXTRA_TITLE, name), SAVE));
        }
    }

    // ------------------------------------------------------------ Dateien
    private void file(int id, String text, Intent i, int request) {
        fileCall = id;
        fileText = text;
        try { startActivityForResult(i.addCategory(Intent.CATEGORY_OPENABLE), request); }
        catch (android.content.ActivityNotFoundException e) { reply(id, 500, ""); }
    }

    /** Status 0 = abgebrochen, 200 = gut, 500 = Fehler. */
    @Override
    protected void onActivityResult(int request, int result, Intent data) {
        super.onActivityResult(request, result, data);
        final int id = fileCall;
        final String text = fileText;
        fileText = null;
        Uri uri = result == RESULT_OK && data != null ? data.getData() : null;
        if (uri == null) { reply(id, 0, ""); return; }
        pool.execute(() -> {
            try {
                if (request == PICK) {
                    try (InputStream in = getContentResolver().openInputStream(uri)) {
                        reply(id, 200, new String(read(in, MAX_BYTES), StandardCharsets.UTF_8));
                    }
                } else {
                    try (OutputStream o = getContentResolver().openOutputStream(uri)) { o.write(text.getBytes(StandardCharsets.UTF_8)); }
                    reply(id, 200, "");
                }
            } catch (Exception e) {
                reply(id, 500, "");
            }
        });
    }
}
