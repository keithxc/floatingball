package com.keithxc.floatingball.home;

import android.content.Context;
import android.content.SharedPreferences;
import com.keithxc.floatingball.core.LauncherConfig;
import java.io.BufferedReader;
import java.io.InputStreamReader;
import java.net.HttpURLConnection;
import java.net.URL;
import java.net.URLEncoder;
import java.nio.charset.StandardCharsets;
import java.util.Locale;
import java.util.concurrent.ExecutorService;
import java.util.concurrent.Executors;
import java.util.function.Consumer;
import java.util.regex.Matcher;
import java.util.regex.Pattern;

/**
 * Lightweight, key-free HTTPS weather client (Open-Meteo + geojs.io fallback) with local cache
 * and optional manual city override (handy when VPN/proxy shifts IP geolocation).
 */
public final class WeatherClient {
    private static final ExecutorService EXEC = Executors.newSingleThreadExecutor();
    private static final String KEY_CITY_CUSTOM = "launcher_weather_city_custom";
    private static final String KEY_CITY_DISPLAY = "launcher_weather_city_display";
    private static final String KEY_TEMP = "launcher_weather_temp";
    private static final String KEY_MIN = "launcher_weather_min";
    private static final String KEY_MAX = "launcher_weather_max";
    private static final String KEY_HUMIDITY = "launcher_weather_humidity";
    private static final String KEY_CODE = "launcher_weather_code";
    private static final String KEY_UPDATED_MS = "launcher_weather_updated_ms";
    private static final long REFRESH_INTERVAL_MS = 30L * 60L * 1000L;
    private static final int TIMEOUT_MS = 6000;

    public static final class Snapshot {
        public final String city;
        public final int tempC;
        public final int minC;
        public final int maxC;
        public final int humidity;
        public final int wmoCode;
        public final long updatedMs;

        public Snapshot(String city, int tempC, int minC, int maxC, int humidity, int wmoCode, long updatedMs) {
            this.city = city == null ? "" : city;
            this.tempC = tempC;
            this.minC = minC;
            this.maxC = maxC;
            this.humidity = humidity;
            this.wmoCode = wmoCode;
            this.updatedMs = updatedMs;
        }

        public String chipText() {
            return weatherIcon(wmoCode) + " " + tempC + "° " + minC + "/" + maxC + "°";
        }

        public String detailText() {
            StringBuilder sb = new StringBuilder();
            if (!city.isEmpty()) sb.append(city).append(' ');
            sb.append(weatherDesc(wmoCode));
            if (humidity >= 0) sb.append(" · 湿").append(humidity).append('%');
            return sb.toString();
        }
    }

    private WeatherClient() {}

    static String customCity(Context ctx) {
        return LauncherConfig.prefs(ctx).getString(KEY_CITY_CUSTOM, "").trim();
    }

    static void setCustomCity(Context ctx, String city) {
        String clean = city == null ? "" : city.trim();
        LauncherConfig.prefs(ctx).edit()
            .putString(KEY_CITY_CUSTOM, clean)
            .putLong(KEY_UPDATED_MS, 0L)
            .apply();
    }

    public static Snapshot cached(Context ctx) {
        SharedPreferences p = LauncherConfig.prefs(ctx);
        long updated = p.getLong(KEY_UPDATED_MS, 0L);
        if (updated <= 0L) return null;
        return new Snapshot(
            p.getString(KEY_CITY_DISPLAY, ""),
            p.getInt(KEY_TEMP, 0),
            p.getInt(KEY_MIN, 0),
            p.getInt(KEY_MAX, 0),
            p.getInt(KEY_HUMIDITY, -1),
            p.getInt(KEY_CODE, 0),
            updated
        );
    }

    static boolean isStale(Snapshot snap, long nowMs) {
        return snap == null || nowMs - snap.updatedMs >= REFRESH_INTERVAL_MS;
    }

    public static void refreshAsync(Context ctx, Snapshot current, boolean force, Consumer<Snapshot> onResult) {
        if (!force && !isStale(current, System.currentTimeMillis())) return;
        Context appCtx = ctx.getApplicationContext();
        EXEC.execute(() -> {
            Snapshot snap = fetchAndCache(appCtx);
            if (snap != null && onResult != null) onResult.accept(snap);
        });
    }

    static Snapshot fetchAndCache(Context ctx) {
        try {
            String custom = customCity(ctx);
            GeoPoint point = custom.isEmpty() ? detectIpLocation() : geocodeCity(custom);
            if (point == null) return cached(ctx);
            String forecastUrl = String.format(Locale.US,
                "https://api.open-meteo.com/v1/forecast?latitude=%.4f&longitude=%.4f"
                    + "&current=temperature_2m,relative_humidity_2m,weather_code"
                    + "&daily=temperature_2m_max,temperature_2m_min&timezone=auto&forecast_days=1",
                point.lat, point.lon);
            String json = httpGet(forecastUrl);
            Snapshot snap = parseForecast(json, point.city, System.currentTimeMillis());
            if (snap != null) saveCache(ctx, snap);
            return snap != null ? snap : cached(ctx);
        } catch (Throwable ignored) {
            return cached(ctx);
        }
    }

    private static void saveCache(Context ctx, Snapshot s) {
        LauncherConfig.prefs(ctx).edit()
            .putString(KEY_CITY_DISPLAY, s.city)
            .putInt(KEY_TEMP, s.tempC)
            .putInt(KEY_MIN, s.minC)
            .putInt(KEY_MAX, s.maxC)
            .putInt(KEY_HUMIDITY, s.humidity)
            .putInt(KEY_CODE, s.wmoCode)
            .putLong(KEY_UPDATED_MS, s.updatedMs)
            .apply();
    }

    static final class GeoPoint {
        final double lat, lon;
        final String city;
        GeoPoint(double lat, double lon, String city) {
            this.lat = lat; this.lon = lon; this.city = city == null ? "" : city;
        }
    }

    private static GeoPoint detectIpLocation() {
        try {
            GeoPoint p = parseGeoJson(httpGet("https://get.geojs.io/v1/ip/geo.json"));
            if (p != null) return p;
        } catch (Throwable ignored) {}
        try {
            return parseGeoJson(httpGet("https://ipwho.is/"));
        } catch (Throwable ignored) {
            return null;
        }
    }

    private static GeoPoint geocodeCity(String city) throws Exception {
        String encoded = URLEncoder.encode(city, "UTF-8");
        String json = httpGet("https://geocoding-api.open-meteo.com/v1/search?name="
            + encoded + "&count=1&language=zh&format=json");
        Double lat = extractNumber(json, "latitude");
        Double lon = extractNumber(json, "longitude");
        if (lat == null || lon == null) return null;
        String resolvedName = extractString(json, "name");
        return new GeoPoint(lat, lon, resolvedName.isEmpty() ? city : resolvedName);
    }

    static GeoPoint parseGeoJson(String json) {
        if (json == null || json.isEmpty()) return null;
        Double lat = extractNumber(json, "latitude");
        Double lon = extractNumber(json, "longitude");
        if (lat == null || lon == null) return null;
        String city = extractString(json, "city");
        if (city.isEmpty()) city = extractString(json, "region");
        return new GeoPoint(lat, lon, city);
    }

    static Snapshot parseForecast(String json, String city, long nowMs) {
        if (json == null || json.isEmpty()) return null;
        int curIdx = json.indexOf("\"current\"");
        int dailyIdx = json.indexOf("\"daily\"");
        if (curIdx < 0) return null;
        String curPart = dailyIdx > curIdx ? json.substring(curIdx, dailyIdx) : json.substring(curIdx);
        String dailyPart = dailyIdx >= 0 ? json.substring(dailyIdx) : "";
        Double temp = extractNumber(curPart, "temperature_2m");
        if (temp == null) return null;
        Double hum = extractNumber(curPart, "relative_humidity_2m");
        Double code = extractNumber(curPart, "weather_code");
        Double maxD = extractFirstArrayNumber(dailyPart, "temperature_2m_max");
        Double minD = extractFirstArrayNumber(dailyPart, "temperature_2m_min");
        int tempC = (int) Math.round(temp);
        int maxC = maxD != null ? (int) Math.round(maxD) : tempC;
        int minC = minD != null ? (int) Math.round(minD) : tempC;
        int humidity = hum != null ? (int) Math.round(hum) : -1;
        int wmo = code != null ? (int) Math.round(code) : 0;
        return new Snapshot(city, tempC, minC, maxC, humidity, wmo, nowMs);
    }

    static String weatherIcon(int wmo) {
        if (wmo == 0) return "☀";
        if (wmo <= 2) return "⛅";
        if (wmo == 3) return "☁";
        if (wmo == 45 || wmo == 48) return "🌫";
        if (wmo >= 51 && wmo <= 67) return "🌧";
        if (wmo >= 71 && wmo <= 77) return "❄";
        if (wmo >= 80 && wmo <= 82) return "🌦";
        if (wmo >= 85 && wmo <= 86) return "🌨";
        if (wmo >= 95) return "⛈";
        return "⛅";
    }

    static String weatherDesc(int wmo) {
        if (wmo == 0) return "晴";
        if (wmo == 1) return "晴间多云";
        if (wmo == 2) return "多云";
        if (wmo == 3) return "阴";
        if (wmo == 45 || wmo == 48) return "雾";
        if (wmo >= 51 && wmo <= 57) return "毛毛雨";
        if (wmo >= 61 && wmo <= 67) return "雨";
        if (wmo >= 71 && wmo <= 77) return "雪";
        if (wmo >= 80 && wmo <= 82) return "阵雨";
        if (wmo >= 85 && wmo <= 86) return "阵雪";
        if (wmo >= 95) return "雷雨";
        return "多云";
    }

    private static Double extractNumber(String json, String key) {
        Pattern p = Pattern.compile("\"" + Pattern.quote(key) + "\"\\s*:\\s*\"?(-?\\d+(?:\\.\\d+)?)\"?");
        Matcher m = p.matcher(json);
        return m.find() ? Double.valueOf(m.group(1)) : null;
    }

    private static Double extractFirstArrayNumber(String json, String key) {
        Pattern p = Pattern.compile("\"" + Pattern.quote(key) + "\"\\s*:\\s*\\[\\s*(-?\\d+(?:\\.\\d+)?)");
        Matcher m = p.matcher(json);
        return m.find() ? Double.valueOf(m.group(1)) : null;
    }

    private static String extractString(String json, String key) {
        Pattern p = Pattern.compile("\"" + Pattern.quote(key) + "\"\\s*:\\s*\"((?:\\\\.|[^\"\\\\])*)\"");
        Matcher m = p.matcher(json);
        if (!m.find()) return "";
        return unescapeJson(m.group(1));
    }

    private static String unescapeJson(String s) {
        StringBuilder out = new StringBuilder(s.length());
        for (int i = 0; i < s.length(); i++) {
            char c = s.charAt(i);
            if (c == '\\' && i + 1 < s.length()) {
                char next = s.charAt(++i);
                if (next == 'u' && i + 4 < s.length()) {
                    try {
                        out.append((char) Integer.parseInt(s.substring(i + 1, i + 5), 16));
                        i += 4;
                        continue;
                    } catch (NumberFormatException ignored) {}
                }
                out.append(next);
            } else {
                out.append(c);
            }
        }
        return out.toString();
    }

    private static String httpGet(String urlStr) throws Exception {
        HttpURLConnection conn = (HttpURLConnection) new URL(urlStr).openConnection();
        conn.setConnectTimeout(TIMEOUT_MS);
        conn.setReadTimeout(TIMEOUT_MS);
        conn.setRequestProperty("User-Agent", "FloatingBall-Android/0.1.0");
        try {
            if (conn.getResponseCode() != 200) return "";
            StringBuilder sb = new StringBuilder();
            try (BufferedReader br = new BufferedReader(
                    new InputStreamReader(conn.getInputStream(), StandardCharsets.UTF_8))) {
                char[] buf = new char[2048];
                int n;
                while ((n = br.read(buf)) >= 0 && sb.length() < 32768) sb.append(buf, 0, n);
            }
            return sb.toString();
        } finally {
            conn.disconnect();
        }
    }
}
