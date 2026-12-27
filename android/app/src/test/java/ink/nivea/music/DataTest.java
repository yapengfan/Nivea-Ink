package ink.nivea.music;

import org.json.*;
import org.junit.Test;
import java.io.*;
import java.nio.charset.StandardCharsets;
import java.nio.file.*;
import java.time.*;
import java.util.*;
import java.util.zip.CRC32;
import static org.junit.Assert.*;

public class DataTest {
    static final long NOW = Instant.parse("2026-12-26T07:21:05.013Z").toEpochMilli();
    static final long DAY=Agenda.day(NOW), HOUR=3600000L;
    static final Agenda.Query VISIBLE=new Agenda.Query(DAY-10,DAY,0);
    static final News.Feed GUARD=News.FEEDS[3];
    static String read(Payload p){ return new String(p.bytes,StandardCharsets.UTF_8); }
    static JSONObject json(Payload p) throws Exception {return new JSONObject(read(p));}
    static JSONObject inner(Payload p) throws Exception {return json(p).getJSONObject("payload");}

    static JSONArray repos() throws Exception {
        return new JSONArray().put(new JSONObject().put("name","ink-paper").put("private",false)
                .put("owner",new JSONObject().put("login","ink-test"))
                .put("stargazers_count",7).put("forks_count",0).put("language","C++")
                .put("pushed_at",Payload.at(NOW-5000)).put("description","A test repository"));
    }
    static JSONObject weather() throws Exception {
        JSONObject current=new JSONObject().put("time",NOW/1000).put("temperature_2m",-3.2)
                .put("relative_humidity_2m",76).put("apparent_temperature",-5)
                .put("weather_code",73).put("wind_speed_10m",12);
        JSONObject hours=new JSONObject().put("time",new JSONArray().put(NOW/1000-1023))
                .put("precipitation_probability",new JSONArray().put(40));
        JSONObject daily=new JSONObject();
        for(int i=0;i<6;i++) {
            daily.append("time",Agenda.midnight(DAY+i)/1000);
            daily.append("temperature_2m_max",3+i);
            daily.append("temperature_2m_min",-7+i);
            daily.append("weather_code",i==0?73:i==1?99:1);
            daily.append("precipitation_probability_max",i*10);
        }
        return new JSONObject().put("current",current).put("hourly",hours)
                .put("timezone","Asia/Shanghai").put("daily",daily);
    }
    static JSONObject quota() throws Exception {
        return Payload.envelope("codex.quota","computer",NOW)
                .put("data",new JSONObject()
                        .put("fiveHour",new JSONObject().put("remainingPercent",0).put("resetAt",JSONObject.NULL))
                        .put("weekly",new JSONObject().put("remainingPercent",79.5).put("resetAt",Payload.at(NOW+HOUR))));
    }
    static List<Agenda.Event> events(){
        long start=Agenda.midnight(DAY);
        return new ArrayList<>(List.of(
                new Agenda.Event(4,"Note",start+14*HOUR,start+15*HOUR,false),
                new Agenda.Event(2,"全天",DAY*86400000L,(DAY+1)*86400000L,true),
                new Agenda.Event(3,"跨日",start-HOUR,start+HOUR,false),
                new Agenda.Event(4,"Note",start+14*HOUR,start+15*HOUR,false),
                new Agenda.Event(5,"Touch".repeat(10)+"中文".repeat(100),start+16*HOUR,start+17*HOUR,false),
                new Agenda.Event(1,"Past",start-HOUR,start,false)));
    }
    static List<News.Article> rss() throws Exception {
        String xml="<rss><channel><item><title>Field notes</title>"
                +"<link>https://example.com/a?utm_source=a&amp;id=8#foot</link>"
                +"<pubDate>Thu, 24 Dec 2026 03:00:00 GMT</pubDate>"
                +"<description><![CDATA[<p> Test &amp; sample </p>]]></description></item></channel></rss>";
        return News.parse(GUARD,xml);
    }

    @Test public void forecastDatesAndValidity() throws Exception {
        JSONObject v=weather();
        JSONObject wire=json(Weather.packet(v,"Test",NOW));
        assertEquals(5,wire.getJSONObject("forecast").getJSONArray("days").length());
        assertEquals("snow",wire.getJSONObject("data").getString("conditionCode"));
        assertEquals(40,wire.getJSONObject("data").getInt("precipitationProbability"));
        assertThrows(Exception.class,()->Weather.packet(v,"Test",NOW+HOUR));
        v.getJSONObject("daily").getJSONArray("time").put(3,NOW/1000);
        assertThrows(Exception.class,()->Weather.packet(v,"Test",NOW));
    }

    @Test public void publicRepositoriesOnly() throws Exception {
        JSONArray rows=repos();
        assertTrue(GitHub.valid("ink-test"));
        assertFalse(GitHub.valid("../bad"));
        assertFalse(GitHub.valid("a--b"));
        assertEquals(7,json(GitHub.packet(rows,"ink-test",NOW)).getJSONObject("data").getInt("stars"));
        assertThrows(Exception.class,()->GitHub.packet(rows,"other",NOW));
        rows.getJSONObject(0).put("private",true);
        assertThrows(Exception.class,()->GitHub.packet(rows,"ink-test",NOW));
        assertEquals(0,json(GitHub.packet(new JSONArray(),"empty",NOW)).getJSONObject("data").getInt("owned"));
    }

    @Test public void noGuessingAndNoSecrets() throws Exception {
        JSONObject q=quota();
        Payload p=Quota.parse(q.toString(),NOW+500);
        assertEquals(NOW+600000,p.expires);
        assertEquals("cached",inner(p).getString("status"));
        JSONObject clean=inner(p).getJSONObject("snapshot");
        assertEquals(Payload.at(NOW),clean.getString("updatedAt"));
        assertTrue(clean.getJSONObject("data").getJSONObject("fiveHour").isNull("resetAt"));
        assertThrows(Exception.class,()->Quota.parse(q.toString(),NOW-200000));
        assertThrows(Exception.class,()->Quota.parse(q.toString()+"x",NOW));
        assertThrows(Exception.class,()->Quota.parse(q.put("extra","refuse").toString(),NOW));
        assertThrows(Exception.class,()->Quota.parse(quota().put("source","phone").toString(),NOW));
        JSONObject huge=quota();
        huge.getJSONObject("data").getJSONObject("weekly").put("remainingPercent",101);
        assertThrows(Exception.class,()->Quota.parse(huge.toString(),NOW));
    }
    @Test public void selectedDayAllDayExclusiveAndPaging() throws Exception {
        JSONObject t=inner(Agenda.project(events(),null,NOW,"test"));
        JSONArray e=t.getJSONObject("data").getJSONArray("events");
        assertEquals(4,e.length());
        assertTrue(e.getJSONObject(0).getBoolean("allDay"));
        assertEquals("跨日",e.getJSONObject(1).getString("title"));
        JSONObject page=inner(Agenda.project(events(),VISIBLE,NOW,"test"));
        assertEquals(3,page.getJSONArray("events").length());
        assertEquals(2,page.getJSONArray("counts").getInt(9));
        assertEquals(4,page.getJSONArray("counts").getInt(10));
        assertEquals(0,page.getJSONArray("counts").getInt(11));
        assertTrue(page.getJSONArray("events").getJSONObject(1).isNull("start"));
        Agenda.Query second=new Agenda.Query(DAY-10,DAY,3);
        JSONObject rest=inner(Agenda.project(events(),second,NOW,"test"));
        assertEquals(1,rest.getJSONArray("events").length());
        assertTrue(rest.getJSONArray("events").getJSONObject(0).getString("title").getBytes(StandardCharsets.UTF_8).length<=256);
        assertEquals("empty",inner(Agenda.project(events(),new Agenda.Query(DAY-10,DAY+1,0),NOW,"test")).getString("state"));
        assertEquals("error",inner(Agenda.unavailable(second,"test",NOW)).getString("state"));
        assertThrows(Exception.class,()->new Agenda.Query(DAY,DAY+42,0));
        assertThrows(Exception.class,()->new Agenda.Query(DAY,DAY,1));
        assertEquals(DAY+1,Agenda.day(Agenda.midnight(DAY+1)));
    }
    @Test public void feedFormatsBoundariesAndDedup() throws Exception {
        List<News.Article> list=rss();
        assertEquals("https://example.com/a?id=8",list.get(0).link);
        assertEquals("Test & sample",list.get(0).summary);
        list.addAll(rss());
        list.addAll(News.parse(News.FEEDS[0],"<feed><entry><title>Atom</title><link href='https://example.com/b'/>"
                +"<published>2026-12-23T04:00:00+08:00</published></entry></feed>"));
        list.addAll(News.parse(News.FEEDS[5],"<rdf:RDF xmlns:rdf='urn:rdf'><item><title>Research</title>"
                +"<description>Published online: 25 December 2026</description></item></rdf:RDF>"));
        JSONObject result=json(News.packet(list,List.of("Other"),NOW));
        assertEquals("partial_failure",result.getString("state"));
        JSONArray items=result.getJSONArray("items");
        assertEquals(3,items.length());
        assertEquals("Research",items.getJSONObject(0).getString("title"));
        assertTrue(items.getJSONObject(0).isNull("publishedAt"));
        assertThrows(Exception.class,()->News.parse(GUARD,"<html>Client Challenge</html>"));
        assertThrows(Exception.class,()->News.parse(GUARD,"<!DOCTYPE rss><rss/>"));
        assertThrows(Exception.class,()->News.parse(GUARD,"<rss><channel>"));
        assertThrows(IOException.class,()->Http.read(new ByteArrayInputStream(new byte[33]),32));
        assertThrows(IOException.class,()->Http.read(new ByteArrayInputStream(new byte[]{(byte)0x80}),32));
        assertThrows(Exception.class,()->Http.get("https://example.invalid/",100));
    }

    @Test public void localRssNeverLooksLive() throws Exception {
        String feed="<rss><channel><item><title>Saved</title><link>https://apnews.com/article/1</link></item></channel></rss>";
        Payload p=News.saved(feed,NOW-12345,NOW);
        JSONObject doc=json(p);
        assertTrue(doc.getBoolean("usingCache"));
        assertEquals(Payload.at(NOW-12345),doc.getString("updatedAt"));
        assertEquals("Associated Press",doc.getJSONArray("items").getJSONObject(0).getString("source"));
        assertThrows(Exception.class,()->News.saved(feed,0,NOW));
        assertThrows(Exception.class,()->News.saved("<rss/>",NOW,NOW));
    }
    @Test public void oneBadPublisherCannotBlockOthers() throws Exception {
        long start=System.nanoTime();
        Payload p=News.fetch((1<<0)|(1<<3),feed->{
            if(feed==News.FEEDS[0]) Thread.sleep(8000);
            return "<rss><channel><item><title>Working</title></item></channel></rss>";
        },500);
        assertTrue(System.nanoTime()-start<4_000_000_000L);
        assertEquals("partial_failure",json(p).getString("state"));
        assertEquals(1,json(p).getJSONArray("items").length());
        assertThrows(IOException.class,()->News.fetch(News.ALL,feed->{throw new IOException();},500));
    }

    private static void caps(Dispatch d,boolean supported,int offset,long t) throws Exception {
        JSONObject cap=new JSONObject().put("first",DAY-10).put("day",DAY).put("offset",offset);
        if (supported) cap.put("mobile",1);
        d.capabilities(cap.toString().getBytes(StandardCharsets.UTF_8),t);
    }
    @Test public void legacyBoardAndNewBoardFallback() throws Exception {
        Dispatch d=new Dispatch(true,true);
        Payload git=GitHub.packet(repos(),"ink-test",NOW);
        Payload weather=Weather.packet(weather(),"Paris",NOW);
        d.update(git); d.update(weather);
        assertNull(d.take(0,NOW));
        caps(d,false,0,0);
        assertFalse(d.supported(Source.GITHUB));
        assertEquals(weather,d.take(0,NOW)); d.delivered();
        assertNull(d.take(0,NOW));
        assertNull(d.take(30000,NOW));
        d.reset();
        caps(d,true,-1,40000);
        assertTrue(d.supported(Source.CALENDAR));
        assertNull(d.query());
        assertEquals(weather,d.take(40000,NOW));
        d.delivered();
        assertEquals(git,d.take(40000,NOW)); d.delivered();
        assertNull(d.take(40000,NOW));
        d.capabilities("{\"mobile\":1}".getBytes(StandardCharsets.UTF_8),65000);
        assertFalse(d.supported(Source.CALENDAR));
        assertTrue(d.supported(Source.GITHUB));
    }
    @Test public void rangeDependsOnTodayAndActualPage() throws Exception {
        Dispatch d=new Dispatch(false,true);
        caps(d,true,0,0);
        Payload range=Agenda.project(events(),VISIBLE,NOW,"t");
        assertTrue(d.update(range));
        assertNull(d.take(0,NOW));
        Payload cal=Agenda.project(events(),null,NOW,"t");
        d.update(cal);
        caps(d,true,0,15000);
        assertEquals(cal,d.take(15000,NOW)); d.delivered();
        assertEquals(range,d.take(15000,NOW)); d.delivered();
        caps(d,true,3,30000);
        assertFalse(d.update(range));
        assertNull(d.take(30000,NOW));
        assertTrue(d.update(Agenda.project(events(),d.query(),NOW,"t")));
        assertEquals(Source.RANGE,d.take(30100,NOW).source);
        d.delivered(); d.reset();
        assertNull(d.query());
        assertFalse(d.update(range));
    }
    @Test public void ackRaceRetryAndExpiry() throws Exception {
        Dispatch d=new Dispatch(false,false);
        Payload old=Quota.parse(quota().toString(),NOW);
        Payload newer=Quota.parse(quota().put("updatedAt",Payload.at(NOW+5)).toString(),NOW+5);
        d.update(old);
        assertSame(old,d.take(0,NOW));
        d.update(newer);
        assertNull(d.take(0,NOW));
        d.delivered();
        assertFalse(d.acknowledged(Source.QUOTA));
        assertSame(newer,d.take(1,NOW+5));
        d.reject(1); d.reset();
        assertNull(d.take(2,NOW+5));
        assertSame(newer,d.take(61000,NOW+61000));
        d.delivered();
        d.update(newer);
        assertNull(d.take(71000,NOW+71000));
        assertEquals(Long.MAX_VALUE,d.due(NOW+71000));
        d.reset();
        assertNull(d.take(800000,NOW+800000));
    }

    @Test public void previewAndServiceSharePublicRequestsOnly() throws Exception {
        PublicWindow w=new PublicWindow();
        Payload git=GitHub.packet(repos(),"ink-test",NOW);
        w.save("ink-test",git,10);
        assertSame(git,w.get(Source.GITHUB,"ink-test",25,NOW+15));
        assertEquals(Source.GITHUB.period-15,w.waitMs(git,25));
        assertNull(w.get(Source.GITHUB,"Bob",25,NOW+15));
        assertNull(w.get(Source.GITHUB,"ink-test",25,git.expires));
        assertNull(w.get(Source.GITHUB,"ink-test",10+Source.GITHUB.period,NOW+Source.GITHUB.period));
        w.forget(Source.GITHUB);
        assertNull(w.get(Source.GITHUB,"ink-test",26,NOW+16));
        w.limit(Source.GITHUB,20,new Http.Limited(1800));
        assertThrows(Http.Limited.class,()->w.get(Source.GITHUB,"Bob",900000,NOW));
        assertNull(w.get(Source.GITHUB,"ink-test",1800020,NOW));
        assertTrue(PublicWindow.eligible(Source.WEATHER,"a"));
        assertTrue(PublicWindow.eligible(Source.NEWS,"63"));
        assertFalse(PublicWindow.eligible(Source.NEWS,"content://local/rss"));
        for (Source s : new Source[]{Source.CALENDAR, Source.QUOTA, Source.MUSIC, Source.RANGE})
            assertFalse(PublicWindow.eligible(s,"x"));
    }

    static void export(int id,Payload p) throws Exception {
        Path dir=Path.of(System.getProperty("ink.wire"));
        Files.createDirectories(dir);
        WirePacket w=new WirePacket(p.type,p.bytes,id,128);
        try(DataOutputStream out=new DataOutputStream(Files.newOutputStream(dir.resolve(id+".bin")))) {
            for(int i=0;i<w.chunks;i++) {
                byte[] frame=w.frame(i);
                out.writeShort(frame.length); out.write(frame);
            }
        }
        CRC32 crc=new CRC32();crc.update(p.bytes);
        assertEquals(w.crc,crc.getValue());
    }
    @Test public void hostFrames() throws Exception {
        export(601,Weather.packet(weather(),"Test",NOW));
        export(602,News.packet(rss(),List.of(),NOW));
        export(603,GitHub.packet(repos(),"ink-test",NOW));
        export(604,Agenda.project(events(),null,NOW,"test"));
        export(605,Quota.parse(quota().toString(),NOW));
        export(606,Agenda.project(events(),VISIBLE,NOW,"test"));
        export(607,Agenda.project(events(),new Agenda.Query(DAY-10,DAY,3),NOW,"test"));
        export(608,Agenda.unavailable(VISIBLE,"test",NOW));
        export(609,Agenda.project(events(),new Agenda.Query(DAY-10,DAY+1,0),NOW,"test"));
        export(610,GitHub.packet(new JSONArray(),"empty",NOW));
        export(611,Agenda.project(new ArrayList<>(),null,NOW,"test"));
        export(612,News.packet(new ArrayList<>(),List.of(),NOW));
    }
    static String cached(Path file) throws IOException {return new String(Files.readAllBytes(file),StandardCharsets.UTF_8);}
    @Test public void capturedPublicResponsesWhenProvided() throws Exception {
        String fixture=System.getenv("INK_PUBLIC_FIXTURES");
        if(fixture==null) return; // live endpoints never required by the test suite
        Path dir=Path.of(fixture);
        JSONObject raw=new JSONObject(cached(dir.resolve("weather.dat")));
        long recorded=raw.getJSONObject("current").getLong("time")*1000L;
        Payload w=Weather.packet(raw,"Paris",recorded);
        Payload g=GitHub.packet(new JSONArray(cached(dir.resolve("github.dat"))),"octocat",recorded);
        List<News.Article> articles=News.parse(News.FEEDS[3],cached(dir.resolve("guardian-world.dat")));
        int guardian=articles.size();
        articles.addAll(News.parse(News.FEEDS[4],cached(dir.resolve("ap-top.dat"))));
        assertTrue(guardian>0 && articles.size()>guardian);
        Payload n=News.packet(articles,List.of("BBC","Nature"),Math.max(System.currentTimeMillis(),recorded+3600000));
        int count=json(n).getJSONArray("items").length();
        System.out.println("Public captures: Weather "+w.bytes.length+", GitHub "+g.bytes.length
                +", Guardian "+guardian+", AP "+(articles.size()-guardian)+", NEWS "+count+" items "+n.bytes.length+" bytes");
        assertTrue(n.bytes.length<=32768 && count>0 && count<=20);
        export(621,w);export(622,g);export(623,n);
    }
}
