package com.keithxc.floatingball.home;

import static org.junit.Assert.*;
import org.junit.Test;

public class WeatherClientTest {
    @Test public void parsesGeoJsAndOpenMeteoForecastCleanly() {
        String geo = "{\"latitude\":\"31.2304\",\"longitude\":\"121.4737\",\"city\":\"Shanghai\",\"region\":\"Shanghai\"}";
        WeatherClient.GeoPoint pt = WeatherClient.parseGeoJson(geo);
        assertNotNull(pt);
        assertEquals(31.2304, pt.lat, 0.0001);
        assertEquals(121.4737, pt.lon, 0.0001);
        assertEquals("Shanghai", pt.city);

        String forecast = "{\"current\":{\"temperature_2m\":14.4,\"relative_humidity_2m\":58,\"weather_code\":2},"
            + "\"daily\":{\"temperature_2m_max\":[17.6],\"temperature_2m_min\":[7.2]}}";
        WeatherClient.Snapshot snap = WeatherClient.parseForecast(forecast, "上海", 1_000_000L);
        assertNotNull(snap);
        assertEquals("上海", snap.city);
        assertEquals(14, snap.tempC);
        assertEquals(7, snap.minC);
        assertEquals(18, snap.maxC);
        assertEquals(58, snap.humidity);
        assertEquals(2, snap.wmoCode);
        assertEquals("⛅ 14° 7/18°", snap.chipText());
        assertEquals("上海 多云 · 湿58%", snap.detailText());
        assertFalse(WeatherClient.isStale(snap, 1_000_000L + 10 * 60_000L));
        assertTrue(WeatherClient.isStale(snap, 1_000_000L + 31 * 60_000L));
    }

    @Test public void weatherDescriptionsCoverAllMainWmoGroups() {
        assertEquals("晴", WeatherClient.weatherDesc(0));
        assertEquals("多云", WeatherClient.weatherDesc(2));
        assertEquals("阴", WeatherClient.weatherDesc(3));
        assertEquals("雾", WeatherClient.weatherDesc(45));
        assertEquals("雨", WeatherClient.weatherDesc(63));
        assertEquals("雪", WeatherClient.weatherDesc(73));
        assertEquals("雷雨", WeatherClient.weatherDesc(95));
        assertNull(WeatherClient.parseForecast("{}", "上海", 1L));
        assertNull(WeatherClient.parseGeoJson(""));
    }
}
