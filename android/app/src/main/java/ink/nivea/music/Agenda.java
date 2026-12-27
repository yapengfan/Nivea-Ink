package ink.nivea.music;

import org.json.*;
import java.time.*;
import java.time.format.DateTimeFormatter;
import java.nio.charset.StandardCharsets;
import java.util.*;
import static ink.nivea.music.Payload.*;

/** Browser requests use Unix civil days, not milliseconds. All-day event dates
 * come from UTC midnight in CalendarContract, timed events follow Shanghai. */
final class Agenda {
    static final ZoneId ZONE=ZoneId.of("Asia/Shanghai");
    private static final DateTimeFormatter HM=DateTimeFormatter.ofPattern("HH:mm", Locale.ROOT);

    static final class Query {
        final long first,day;
        final int offset;
        Query(long first,long day,int offset) {
            if(first < -719162 || first>2932896-41 || day<first || day>=first+42 ||
                    offset<0 || offset>=100000 || offset%3!=0) throw new IllegalArgumentException("range");
            this.first=first;this.day=day;this.offset=offset;
        }
        static Query read(JSONObject d) throws JSONException {
            if(!d.has("offset") || integer(d.get("offset"),-1,99999)<0) return null;
            return new Query(integer(d.get("first"),-719162,2932896), integer(d.get("day"),-719162,2932896),
                    (int)integer(d.get("offset"),0,99999));
        }
        String key() { return first+"/"+day+"/"+offset; }
    }

    static final class Event {
        final String id,title;
        final long start,end,first,until;
        final boolean allDay;
        final int begin,finish;
        final boolean midnight;
        Event(long eventId,String title,long start,long end,boolean allDay) {
            if(end<=start) throw new IllegalArgumentException("interval");
            this.id=News.hash(eventId+"@"+start);
            this.title=required(title,256); this.allDay=allDay;this.start=start;this.end=end;
            ZoneId zone=allDay?ZoneOffset.UTC:ZONE;
            ZonedDateTime a=Instant.ofEpochMilli(start).atZone(zone), b=Instant.ofEpochMilli(end).atZone(zone);
            first=a.toLocalDate().toEpochDay();
            midnight=b.toLocalTime().equals(LocalTime.MIDNIGHT);
            until=b.toLocalDate().toEpochDay()+(midnight?0:1);
            begin=a.getHour()*60+a.getMinute();
            finish=b.getHour()*60+b.getMinute();
        }
        boolean covers(long day) { return day>=first && day<until; }
        JSONObject today() throws JSONException {
            JSONObject row=new JSONObject().put("id",id).put("title",title).put("allDay",allDay);
            if(allDay) return row.put("startDate",LocalDate.ofEpochDay(first).toString())
                    .put("endDate",LocalDate.ofEpochDay(until).toString());
            return row.put("startAt",at(start)).put("endAt",at(end));
        }
        JSONObject card(long day) throws JSONException {
            String s=title;
            if (s.getBytes(StandardCharsets.UTF_8).length>256) {
                while(s.getBytes(StandardCharsets.UTF_8).length>253)
                    s=s.substring(0,s.offsetByCodePoints(s.length(),-1));
                s+="…";
            }
            return new JSONObject().put("title",s).put("allDay",allDay).put("spans",until-first>1)
                    .put("start",!allDay && day==first ? begin : JSONObject.NULL)
                    .put("end",!allDay && day==until-1 ? (midnight?1440:finish) : JSONObject.NULL);
        }
    }

    static long day(long now) { return Instant.ofEpochMilli(now).atZone(ZONE).toLocalDate().toEpochDay(); }
    static long midnight(long day) { return LocalDate.ofEpochDay(day).atStartOfDay(ZONE).toInstant().toEpochMilli(); }

    static Payload project(List<Event> rows, Query query, long now, String scope) throws JSONException {
        long day=query==null?day(now):query.day;
        rows.sort(Comparator.comparing((Event e)->!e.allDay).thenComparingLong(e->e.start)
                .thenComparingLong(e->e.end).thenComparing(e->e.id));
        Set<String> ids=new HashSet<>();
        JSONArray items=new JSONArray();
        int[] counts=new int[42];
        StringBuilder detail=new StringBuilder();
        int total=0;
        for(Event e:rows) {
            if(!ids.add(e.id)) continue;
            if(query!=null)
                for(long d=Math.max(e.first,query.first); d<Math.min(e.until,query.first+42);d++)
                    counts[(int)(d-query.first)]++;
            if(!e.covers(day)) continue;
            if(query==null) {
                if(total>=64) throw new IllegalArgumentException("calendar overflow");
                items.put(e.today());
                detail.append(e.allDay?"全天":(e.first<day?"跨日":HM.format(Instant.ofEpochMilli(e.start).atZone(ZONE))))
                        .append("   ").append(e.title).append("\n");
            } else if(total>=query.offset && total<query.offset+3) items.put(e.card(day));
            total++;
        }
        if(query==null) {
            JSONObject data=new JSONObject().put("date",LocalDate.ofEpochDay(day).toString())
                    .put("timezone",ZONE.getId()).put("events",items);
            JSONObject v1=envelope("calendar.today","phone",now).put("data",data);
            return new Payload(Source.CALENDAR,wrap("nivea.phone.calendar",v1),
                    "今日 "+total+" 项  ·  北京时间",total==0?"今日暂无日程":detail.toString().trim(),
                    Math.min(midnight(day+1),now+1800000));
        }
        JSONArray marks=new JSONArray();
        for(int n:counts) marks.put(n);
        JSONObject result=new JSONObject().put("version",1).put("timezone",ZONE.getId())
                .put("first",query.first).put("day",day).put("offset",query.offset)
                .put("state",total==0?"empty":"ready").put("scope",News.hash("android:"+scope))
                .put("updatedAt",at(now)).put("counts",marks).put("total",total).put("events",items);
        return new Payload(Source.RANGE,wrap("nivea.phone.range",result),"月历 "+total+" 项","",
                now+90000,query.key());
    }

    static Payload unavailable(Query query,String scope,long now) throws JSONException {
        JSONObject result=new JSONObject().put("version",1).put("timezone",ZONE.getId())
                .put("first",query.first).put("day",query.day).put("offset",query.offset)
                .put("state","error").put("scope",News.hash("android:"+scope)).put("updatedAt",JSONObject.NULL)
                .put("counts",new JSONArray()).put("total",0).put("events",new JSONArray());
        return new Payload(Source.RANGE,wrap("nivea.phone.range",result),"读取失败","",now+60000,query.key());
    }
}
