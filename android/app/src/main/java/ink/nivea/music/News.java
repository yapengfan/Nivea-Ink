package ink.nivea.music;

import org.json.*;
import org.xml.sax.*;
import org.xml.sax.helpers.DefaultHandler;
import javax.xml.parsers.SAXParserFactory;
import java.io.*;
import java.net.URI;
import java.nio.charset.StandardCharsets;
import java.security.MessageDigest;
import java.text.Normalizer;
import java.time.*;
import java.time.format.DateTimeFormatter;
import java.time.format.DateTimeParseException;
import java.util.*;
import java.util.concurrent.*;
import java.util.regex.*;
import static ink.nivea.music.Payload.*;

/** Publisher feeds only. Never visit article URLs, load images or request full text. */
final class News {
    static final class Feed {
        final String name,url,category,publisher;
        Feed(String name,String url,String category) {
            this.name=name; this.url=url.isEmpty() ? "" : "https://"+url; this.category=category;
            publisher=name.startsWith("BBC") ? "BBC": name;
        }
    }
    static final Feed[] FEEDS = {
            new Feed("BBC World","feeds.bbci.co.uk/news/world/rss.xml","World"),
            new Feed("BBC 中文","feeds.bbci.co.uk/zhongwen/simp/rss.xml","World"),
            new Feed("BBC Technology","feeds.bbci.co.uk/news/technology/rss.xml","Technology"),
            new Feed("The Guardian World","www.theguardian.com/world/rss","World"),
            new Feed("Associated Press","flipboard.com/@associatedpress/top-stories-u7govdf1z.rss","World"),
            new Feed("Nature","www.nature.com/nature.rss","Science")
    };
    static final int ALL=(1<<FEEDS.length)-1;
    static final class Article {
        final Feed from;
        String id="",link="",title="",summary="",date="";
        Instant stamp;
        long order=Long.MIN_VALUE;
        Article(Feed feed) { from=feed; }
    }
    private static final Pattern DAY = Pattern.compile("Published online:\\s*(\\d{2} [A-Za-z]+ \\d{4})(?!\\d)");
    private static final DateTimeFormatter ISSUE = DateTimeFormatter.ofPattern("dd MMMM uuuu",Locale.ENGLISH)
            .withResolverStyle(java.time.format.ResolverStyle.STRICT);
    private static final Pattern MARKUP = Pattern.compile("<[^<>]{1,1024}>");
    private static final Pattern TAGS = Pattern.compile("[\\p{Z}\\p{P}\\s]+");
    private static final Pattern ENTITY = Pattern.compile("&#(x[\\da-fA-F]{1,6}|[0-9]{1,7});");
    private static String plain(String raw, int max) {
        String s=MARKUP.matcher(raw).replaceAll(" ").replace("&nbsp;"," ").replace("&quot;","\"")
                .replace("&apos;","'").replace("&amp;","&").replace("&lt;","<").replace("&gt;",">");
        Matcher m=ENTITY.matcher(s);
        StringBuffer out=new StringBuffer();
        while(m.find()) {
            String num=m.group(1);
            int cp=num.startsWith("x") ? Integer.parseInt(num.substring(1),16) : Integer.parseInt(num);
            m.appendReplacement(out,Character.isValidCodePoint(cp)?Matcher.quoteReplacement(new String(Character.toChars(cp))):" ");
        }
        return MusicPacket.clean(MARKUP.matcher(m.appendTail(out)).replaceAll(" "),max);
    }
    private static String url(String raw) {
        try {
            URI u=URI.create(raw.trim());
            if(u.getHost()==null || u.getUserInfo()!=null ||
                    !("https".equals(u.getScheme()) || "http".equals(u.getScheme()))) return "";
            String clean=raw.trim().split("#",2)[0];
            if(clean.length()>1024) return "";
            String[] split=clean.split("\\?",2);
            if(split.length==1) return clean;
            List<String> args=new ArrayList<>();
            for(String p: split[1].split("&"))
                if(!p.matches("(?i)(?:utm_.*|fbclid|gclid|at_medium|at_campaign)=.*")) args.add(p);
            return split[0]+(args.isEmpty()?"":"?"+String.join("&",args));
        } catch(IllegalArgumentException ex) { return ""; }
    }

    static String hash(String data) {
        try {
            byte[] digest=MessageDigest.getInstance("SHA-256").digest(data.getBytes(StandardCharsets.UTF_8));
            StringBuilder b=new StringBuilder(32);
            for(int i=0;i<16;i++) b.append(Integer.toHexString(256+(digest[i]&255)).substring(1));
            return b.toString();
        } catch(java.security.NoSuchAlgorithmException ex) { throw new IllegalStateException(ex); }
    }

    private static Instant parseDate(String s) {
        try { return OffsetDateTime.parse(s).toInstant(); }
        catch(DateTimeParseException ex) {
            try { return ZonedDateTime.parse(s,DateTimeFormatter.RFC_1123_DATE_TIME).toInstant(); }
            catch(DateTimeParseException ignored) { return null; }
        }
    }
    private static void finish(Article a) {
        a.title=plain(a.title,160);
        a.summary=plain(a.summary,180);
        a.link=url(a.link);
        a.id=hash(a.link.isEmpty()?a.from.name+"|"+(a.id.isEmpty()?a.title:a.id):a.link);
        a.stamp=parseDate(a.date);
        if(a.stamp!=null) a.order=a.stamp.toEpochMilli();
        else if("Nature".equals(a.from.name)) {
            Matcher m=DAY.matcher(a.summary);
            if(m.find()) try {
                // Date-only evidence affects ordering, never fabricate an instant.
                a.order=LocalDate.parse(m.group(1),ISSUE).atStartOfDay(ZoneOffset.UTC).toInstant().toEpochMilli();
            } catch(DateTimeParseException ignored) { /* remains undated */ }
        }
    }

    static List<Article> parse(Feed feed,String xml) throws Exception {
        if(xml.length()>1_048_576 || xml.contains("<!DOCTYPE") || xml.contains("<!ENTITY") ||
                xml.indexOf('\0')>=0) throw new IOException("Unsupported document");
        List<Article> items=new ArrayList<>();
        SAXParserFactory factory=SAXParserFactory.newInstance();
        factory.setNamespaceAware(true);
        factory.setValidating(false);
        XMLReader reader=factory.newSAXParser().getXMLReader();
        reader.setEntityResolver((pub,system)->{throw new SAXException("External entity");});
        reader.setErrorHandler(new DefaultHandler(){
            @Override public void error(SAXParseException ex) throws SAXException { throw ex; }
            @Override public void fatalError(SAXParseException ex) throws SAXException { throw ex; }
        });
        reader.setContentHandler(new DefaultHandler(){
            int depth,itemDepth;
            Article a;
            String key;
            final StringBuilder field=new StringBuilder();
            @Override public void startElement(String ns,String name,String q,Attributes attrs) throws SAXException {
                if (++depth>48) throw new SAXException("depth");
                if(depth==1 && !(name.equals("rss") || name.equals("RDF") || name.equals("feed")))
                    throw new SAXException("Expected a feed");
                if(a==null && (name.equals("item") || name.equals("entry"))) {
                    a=new Article(feed); itemDepth=depth;
                } else if(a!=null && depth==itemDepth+1) {
                    key=name; field.setLength(0);
                    if("link".equals(name) && attrs.getValue("href")!=null &&
                            (attrs.getValue("rel")==null || "alternate".equals(attrs.getValue("rel"))))
                        a.link=attrs.getValue("href");
                } else if(a!=null && key!=null && field.length()<6144) field.append(" ");
            }
            @Override public void characters(char[] s,int start,int len) {
                if(key!=null && field.length()<6144) field.append(s,start,Math.min(len,6144-field.length()));
            }
            @Override public void endElement(String ns,String name,String q) {
                if(a!=null && depth==itemDepth+1) {
                    String v=field.toString().trim();
                    switch(key) {
                        case "title" -> a.title=v;
                        case "guid","id" -> a.id=v;
                        case "link" -> { if(!v.isEmpty()) a.link=v; }
                        case "description","summary" -> a.summary=v;
                        case "pubDate","published","date" -> a.date=v;
                        case "updated" -> { if(a.date.isEmpty()) a.date=v; }
                    }
                    key=null;
                } else if(a!=null && depth==itemDepth) {
                    finish(a);
                    if(!a.title.isEmpty() && items.size()<80) items.add(a);
                    a=null;
                }
                --depth;
            }
        });
        reader.parse(new InputSource(new StringReader(xml)));
        return items;
    }

    // Separate hosts must not wait for each other. The Android HTTPS stack
    // may try several IPs for one host, even with a per-connect timeout.
    private static final ThreadPoolExecutor HTTP = new ThreadPoolExecutor(4,4,10,TimeUnit.SECONDS,
            new ArrayBlockingQueue<>(8),r->new Thread(r,"ink-rss"));
    static { HTTP.allowCoreThreadTimeOut(true); }
    interface Reader { String read(Feed feed) throws Exception; }
    static Payload fetch(int mask) throws Exception {
        return fetch(mask,feed -> Http.get(feed.url,1_048_576),20_000);
    }
    static Payload fetch(int mask,Reader reader,long deadlineMs) throws Exception {
        if (mask<=0 || (mask & ~ALL)!=0) throw new IllegalArgumentException("feeds");
        // Keep different publishers ahead of secondary feeds from one publisher.
        Map<Feed,Future<List<Article>>> jobs=new LinkedHashMap<>();
        long deadline=System.nanoTime()+TimeUnit.MILLISECONDS.toNanos(deadlineMs);
        List<Article> all=new ArrayList<>();
        List<String> failed=new ArrayList<>();
        int valid=0;
        try {
            for(int i:new int[]{0,3,4,5,1,2}) {
                if((mask&(1<<i))==0) continue;
                Feed feed=FEEDS[i];
                try {
                    jobs.put(feed,HTTP.submit(()->parse(feed,reader.read(feed))));
                } catch(RejectedExecutionException full) { failed.add(feed.name); }
            }
            for(Map.Entry<Feed,Future<List<Article>>> job:jobs.entrySet()) {
                try {
                    // A completed future remains available even at zero timeout.
                    all.addAll(job.getValue().get(Math.max(0,deadline-System.nanoTime()),TimeUnit.NANOSECONDS));
                    valid++;
                } catch(ExecutionException | TimeoutException | CancellationException unavailable) {
                    failed.add(job.getKey().name);
                }
            }
        } finally {
            for(Future<?> job:jobs.values()) if(!job.isDone()) job.cancel(true);
            HTTP.purge();
        }
        if(valid==0 || (all.isEmpty() && !failed.isEmpty())) throw new IOException("feeds");
        return packet(all,failed,System.currentTimeMillis());
    }
    /** Explicitly selected public RSS file. Its timestamp comes from the file
     * provider, never from the current poll. File data can only be cached. */
    static Payload saved(String xml,long modified,long now) throws Exception {
        if(modified<=0 || modified>now+120000) throw new IOException("file time");
        Feed local=new Feed("本地 RSS","","");
        List<Article> rows=parse(local,xml);
        if(rows.isEmpty()) throw new IOException("empty file");
        Payload p=packet(rows,List.of(),modified);
        JSONObject doc=new JSONObject(new String(p.bytes,StandardCharsets.UTF_8));
        JSONArray items=doc.getJSONArray("items");
        StringBuilder detail=new StringBuilder();
        for(int i=0;i<items.length();i++) {
            JSONObject item=items.getJSONObject(i);
            item.remove("language");
            item.remove("category");
            // Identify a publisher by its own article domain. Unknown files
            // stay labelled as a file, never the result of a network request.
            String host="";
            try { host=URI.create(item.optString("url","")).getHost(); }
            catch(IllegalArgumentException ignored) { }
            if(host!=null) {
                host=host.toLowerCase(Locale.ROOT);
                if(host.equals("www.theguardian.com")) item.put("source","The Guardian");
                else if(host.equals("apnews.com")) item.put("source","Associated Press");
                else if(host.equals("www.nature.com")) item.put("source","Nature");
                else if(host.equals("www.bbc.com") || host.equals("www.bbc.co.uk")) item.put("source","BBC");
            }
            detail.append(item.getString("source")).append("\n").append(item.getString("title")).append("\n\n");
        }
        doc.put("usingCache",true);
        return new Payload(Source.NEWS,doc,"缓存 · "+items.length()+" 条新闻",
                "文件修改于 "+Instant.ofEpochMilli(modified).atZone(ZoneId.systemDefault())
                        .format(DateTimeFormatter.ofPattern("MM-dd HH:mm",Locale.ROOT))+"\n\n"+detail.toString().trim(),
                modified+90*60_000L);
    }

    static Payload packet(List<Article> all,List<String> failed,long now) throws JSONException {
        all.sort(Comparator.comparingLong((Article a)->a.order).reversed());
        List<Article> unique=new ArrayList<>();
        Set<String> ids=new HashSet<>(), titles=new HashSet<>();
        for(Article a:all) {
            String key=TAGS.matcher(Normalizer.normalize(a.title,Normalizer.Form.NFKC))
                    .replaceAll("").toLowerCase(Locale.ROOT);
            if(a.order>now+120000 || key.isEmpty() || !ids.add(a.id) || !titles.add(key)) continue;
            unique.add(a);
        }
        if(!all.isEmpty() && unique.isEmpty()) throw new IllegalArgumentException("feed content");
        JSONArray items=new JSONArray();
        Map<String,Integer> n=new HashMap<>();
        String previous="";
        StringBuilder detail=new StringBuilder();
        if(!failed.isEmpty()) detail.append("暂不可用  ·  ").append(String.join("、",failed)).append("\n\n");
        JSONObject root=new JSONObject().put("type","news.rss").put("schemaVersion",1)
                .put("state",!failed.isEmpty()?"partial_failure":unique.isEmpty()?"empty":"ready")
                .put("usingCache",false).put("updatedAt",at(now)).put("checkedAt",at(now)).put("items",items);
        int bytes=root.toString().getBytes(StandardCharsets.UTF_8).length;
        while(items.length()<20) {
            Article best=null;
            for(Article a:unique) {
                if(n.getOrDefault(a.from.publisher,0)>=8) continue;
                if(best==null) best=a;
                if(!previous.equals(a.from.publisher)) { best=a; break; }
            }
            if(best==null) break;
            unique.remove(best);
            JSONObject row=new JSONObject().put("id",best.id).put("title",best.title)
                    .put("source",best.from.name).put("category",best.from.category)
                    .put("language",best.from==FEEDS[1]?"zh-CN":"en")
                    .put("publishedAt",best.stamp==null?JSONObject.NULL:at(best.order));
            if(!best.link.isEmpty()) row.put("url",best.link);
            if(!best.summary.isEmpty()) row.put("summary",best.summary);
            int add=row.toString().getBytes(StandardCharsets.UTF_8).length+1;
            if(bytes+add>32768) continue;
            items.put(row);
            bytes+=add;
            previous=best.from.publisher;
            n.put(previous,n.getOrDefault(previous,0)+1);
            detail.append(best.from.name).append("  /  ").append(best.from.category).append("\n")
                    .append(best.title).append("\n\n");
        }
        return new Payload(Source.NEWS,root,items.length()+" 条新闻"+(failed.isEmpty()?"":" · 部分源异常"),
                detail.toString().trim(),now+90*60*1000);
    }
}
