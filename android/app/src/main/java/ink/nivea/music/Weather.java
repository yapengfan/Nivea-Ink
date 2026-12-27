package ink.nivea.music;

import org.json.*;
import java.time.*;
import java.util.*;
import static ink.nivea.music.Payload.*;

/** Mirrors the existing Open-Meteo binding and the five dates after the observation. */
final class Weather {
    static List<JSONObject> cities(String term) throws Exception {
        String url = "https://geocoding-api.open-meteo.com/v1/search?language=zh&count=8&name=" +
                Http.encode(required(term,80));
        JSONArray rows = new JSONObject(Http.get(url, 65536)).optJSONArray("results");
        List<JSONObject> choices = new ArrayList<>();
        for (int i=0; rows!=null && i<rows.length(); i++) {
            JSONObject city = rows.getJSONObject(i);
            String name = required(city.get("name"),80);
            String area = MusicPacket.clean(city.optString("admin1","")+" "+city.optString("country",""),60);
            choices.add(new JSONObject().put("name",name).put("area",area)
                    .put("lat",number(city.get("latitude"),-90,90))
                    .put("lon",number(city.get("longitude"),-180,180)));
        }
        return choices;
    }

    static Payload fetch(String selection) throws Exception {
        JSONObject place = new JSONObject(selection);
        String url = String.format(Locale.ROOT,
                "https://api.open-meteo.com/v1/forecast?latitude=%.3f&longitude=%.3f&timezone=auto" +
                "&current=temperature_2m,apparent_temperature,relative_humidity_2m,wind_speed_10m,weather_code" +
                "&hourly=precipitation_probability&daily=temperature_2m_max,temperature_2m_min,weather_code,precipitation_probability_max" +
                "&forecast_days=6&timeformat=unixtime&temperature_unit=celsius&wind_speed_unit=kmh",
                number(place.get("lat"),-90,90), number(place.get("lon"),-180,180));
        String raw = Http.get(url, 131072);
        return packet(new JSONObject(raw),required(place.get("name"),128),System.currentTimeMillis());
    }

    private static JSONObject condition(Object value) throws JSONException {
        int code = value == null || value == JSONObject.NULL ? -1 : (int)integer(value,0,999);
        String[] pair = switch (code) {
            case 0 -> new String[]{"clear","晴"};
            case 1,2 -> new String[]{"partly_cloudy","少云"};
            case 3 -> new String[]{"cloudy","阴"};
            case 45,48 -> new String[]{"fog","雾"};
            case 51,53,55,56,57 -> new String[]{"rain","毛毛雨"};
            case 61,63,65,66,67 -> new String[]{"rain","雨"};
            case 71,73,75,77,85,86 -> new String[]{"snow","雪"};
            case 80,81,82 -> new String[]{"showers","阵雨"};
            case 95,96,99 -> new String[]{"thunderstorm","雷暴"};
            default -> new String[]{"unknown","未知"};
        };
        return new JSONObject().put("conditionCode",pair[0]).put("conditionText",pair[1]);
    }
    private static Object nullable(Object o,int min,int max) {
        return o==null || o==JSONObject.NULL ? JSONObject.NULL : number(o,min,max);
    }
    private static Object daily(JSONObject d,String field,int i,int min,int max) throws JSONException {
        return nullable(d.getJSONArray(field).get(i),min,max);
    }
    static Payload packet(JSONObject v,String name,long now) throws JSONException {
        JSONObject cur=v.getJSONObject("current"), h=v.getJSONObject("hourly"), d=v.getJSONObject("daily");
        long t=integer(cur.get("time"),0,253402300799L);
        if (t*1000>now+120000 || now-t*1000>=3600000) throw new IllegalArgumentException("old");
        ZoneId zone=ZoneId.of(v.getString("timezone"));
        LocalDate today=Instant.ofEpochSecond(t).atZone(zone).toLocalDate();
        JSONArray times=h.getJSONArray("time");
        Object chance=JSONObject.NULL;
        for (int i=0;i<times.length();i++) {
            long start=times.getLong(i);
            if (start<=t && t<start+3600) {
                chance=nullable(h.getJSONArray("precipitation_probability").get(i),0,100);
                break;
            }
        }
        double c=number(cur.get("temperature_2m"),-100,70);
        JSONObject data=condition(cur.opt("weather_code")).put("temperatureC",c)
                .put("relativeHumidity",number(cur.get("relative_humidity_2m"),0,100))
                .put("windSpeedKph",nullable(cur.opt("wind_speed_10m"),0,500))
                .put("apparentTemperatureC",nullable(cur.opt("apparent_temperature"),-100,70))
                .put("precipitationProbability",chance);
        JSONArray days=new JSONArray();
        StringBuilder detail = new StringBuilder("Open-Meteo  /  ").append(zone);
        for(int i=0;i<6;i++) {
            LocalDate date=Instant.ofEpochSecond(d.getJSONArray("time").getLong(i)).atZone(zone).toLocalDate();
            if(!date.equals(today.plusDays(i))) throw new IllegalArgumentException("day");
            Object hi=daily(d,"temperature_2m_max",i,-100,70), lo=daily(d,"temperature_2m_min",i,-100,70);
            if(hi instanceof Number a && lo instanceof Number b && a.doubleValue()<b.doubleValue())
                throw new IllegalArgumentException("temperature");
            JSONObject forecast=condition(d.getJSONArray("weather_code").get(i));
            if(i==0) data.put("todayHighC",hi).put("todayLowC",lo);
            else days.put(forecast.put("date",date.toString()).put("highC",hi).put("lowC",lo)
                    .put("precipitationProbability",daily(d,"precipitation_probability_max",i,0,100)));
            detail.append("\n").append(date.toString().substring(5)).append("   ")
                    .append(forecast.getString("conditionText")).append("   ")
                    .append(lo==JSONObject.NULL?"—":lo).append(" / ").append(hi==JSONObject.NULL?"—":hi).append(" °C");
        }
        JSONObject p=envelope("weather.current","internet",t*1000).put("provider","Open-Meteo")
                .put("location",new JSONObject().put("name",name)).put("data",data)
                .put("forecast",new JSONObject().put("localDate",today.toString())
                        .put("timezone",zone.getId()).put("days",days));
        return new Payload(Source.WEATHER,p,name+"  ·  "+data.getString("conditionText")+"  "+c+" °C",
                detail.toString(),t*1000+3600000);
    }
}
