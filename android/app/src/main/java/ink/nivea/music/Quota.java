package ink.nivea.music;

import org.json.*;
import java.time.*;
import java.time.format.DateTimeFormatter;
import java.util.Locale;
import static ink.nivea.music.Payload.*;

/** The user selects one existing export. No Codex session, network credential,
 * local observation, or inferred reset is accepted. Always transport as cached. */
final class Quota {
    private static void only(JSONObject o,String... keys) throws JSONException {
        if(o.length()!=keys.length) throw new JSONException("keys");
        for(String key:keys) if(!o.has(key)) throw new JSONException("missing");
    }
    static Payload parse(String raw,long now) throws JSONException {
        JSONTokener input=new JSONTokener(raw);
        Object value=input.nextValue();
        if(!(value instanceof JSONObject o) || input.nextClean()!=0) throw new JSONException("format");
        only(o,"type","schemaVersion","source","updatedAt","data");
        if(!"codex.quota".equals(o.get("type")) || !"computer".equals(o.get("source")) ||
                integer(o.get("schemaVersion"),1,1)!=1) throw new JSONException("origin");
        long t=Instant.parse(o.getString("updatedAt")).toEpochMilli();
        if(t>now+120000 || t<0) throw new JSONException("timestamp");
        JSONObject d=o.getJSONObject("data"), clean=new JSONObject();
        only(d,"fiveHour","weekly");
        StringBuilder detail=new StringBuilder();
        boolean hasValue=false;
        for(String key:new String[]{"fiveHour","weekly"}) {
            JSONObject w=d.getJSONObject(key);
            only(w,"remainingPercent","resetAt");
            Object percent=w.isNull("remainingPercent")?JSONObject.NULL:number(w.get("remainingPercent"),0,100);
            Object reset=w.isNull("resetAt")?JSONObject.NULL:at(Instant.parse(w.getString("resetAt")).toEpochMilli());
            clean.put(key,new JSONObject().put("remainingPercent",percent).put("resetAt",reset));
            if(percent!=JSONObject.NULL) hasValue=true;
            detail.append(key.equals("weekly")?"每周剩余   ":"5 小时剩余   ")
                    .append(percent==JSONObject.NULL?"—":percent+"%").append("\n");
        }
        if(!hasValue) throw new JSONException("unknown");
        String when=Instant.ofEpochMilli(t).atZone(ZoneId.systemDefault())
                .format(DateTimeFormatter.ofPattern("MM-dd HH:mm",Locale.ROOT));
        JSONObject data=new JSONObject().put("status","cached")
                .put("snapshot",envelope("codex.quota","computer",t).put("data",clean));
        return new Payload(Source.QUOTA,wrap("nivea.quota.snapshot",data),
                "电脑快照  ·  "+when,detail.append("采集于 ").append(when).append("，仅转发 10 分钟内的快照。").toString(),
                t+600000);
    }
}
