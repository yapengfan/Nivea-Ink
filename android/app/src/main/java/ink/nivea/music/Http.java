package ink.nivea.music;

import javax.net.ssl.HttpsURLConnection;
import java.io.*;
import java.net.URL;
import java.net.URLEncoder;
import java.nio.ByteBuffer;
import java.nio.charset.StandardCharsets;
import java.util.Locale;

/** Only fixed public endpoints. Never forward app state, cookies, URIs or authorization headers. */
final class Http {
    static final class Limited extends IOException {
        final long retry;
        Limited(long retry) { this.retry = Math.min(86400, Math.max(900, retry)); }
    }
    static String encode(String value) throws UnsupportedEncodingException { return URLEncoder.encode(value, "UTF-8"); }

    static String read(InputStream in, int limit) throws IOException {
        if (in == null) throw new IOException("source");
        try (in; ByteArrayOutputStream bytes = new ByteArrayOutputStream()) {
            byte[] b = new byte[4096];
            int n;
            while ((n = in.read(b)) >= 0) {
                if (Thread.currentThread().isInterrupted()) throw new InterruptedIOException();
                if (bytes.size() + n > limit) throw new IOException("size");
                bytes.write(b,0,n);
            }
            return StandardCharsets.UTF_8.newDecoder().decode(ByteBuffer.wrap(bytes.toByteArray()))
                    .toString().replaceFirst("^\\uFEFF", "");
        }
    }

    static String get(String url, int max) throws IOException {
        URL target = new URL(url);
        for (int attempt = 0; attempt < 3; ++attempt) {
            if (Thread.currentThread().isInterrupted()) throw new InterruptedIOException();
            if (!"https".equals(target.getProtocol()) || target.getUserInfo() != null ||
                    (target.getPort() != -1 && target.getPort() != 443)) throw new IOException("TLS");
            String host = target.getHost().toLowerCase(Locale.ROOT);
            if (!allowed(host)) throw new IOException("host");
            HttpsURLConnection c = (HttpsURLConnection)target.openConnection();
            c.setInstanceFollowRedirects(false);
            c.setConnectTimeout(7000);
            c.setReadTimeout(9000);
            c.setUseCaches(false);
            c.setRequestProperty("User-Agent","Nivea-Ink-Android/0.2");
            c.setRequestProperty("Accept",host.equals("api.github.com") ?
                    "application/vnd.github+json" : "application/rss+xml, application/xml, application/json, */*");
            try {
                int code = c.getResponseCode();
                if ((code==301 || code==302 || code==303 || code==307 || code==308)
                        && c.getHeaderField("Location") != null) {
                    URL next = new URL(target,c.getHeaderField("Location"));
                    if (!host.equalsIgnoreCase(next.getHost())) throw new IOException("redirect");
                    target = next;
                    continue;
                }
                if (code==429 || code==403) {
                    long wait = c.getHeaderFieldInt("Retry-After",900);
                    if (host.equals("api.github.com")) {
                        try { wait = Math.max(wait, Long.parseLong(c.getHeaderField("X-RateLimit-Reset"))
                                - System.currentTimeMillis()/1000); }
                        catch (NumberFormatException ignored) { /* use Retry-After */ }
                    }
                    throw new Limited(wait);
                }
                if (code!=200 || c.getContentLengthLong() > max) throw new IOException("response");
                return read(c.getInputStream(), max);
            } finally { c.disconnect(); }
        }
        throw new IOException("redirect limit");
    }

    private static boolean allowed(String host) {
        return switch (host) {
            case "api.open-meteo.com", "geocoding-api.open-meteo.com", "api.github.com",
                    "feeds.bbci.co.uk", "www.theguardian.com", "flipboard.com", "www.nature.com" -> true;
            default -> false;
        };
    }
}
