package ink.nivea.music;

import org.json.*;
import java.time.Instant;
import java.util.*;
import static ink.nivea.music.Payload.*;

/** Public repository metadata only. No token, no private repos, no fabricated commits. */
final class GitHub {
    static boolean valid(String user) {
        return user != null && user.matches("[a-zA-Z0-9](?:[a-zA-Z0-9-]{0,37}[a-zA-Z0-9])?")
                && !user.contains("--");
    }
    static Payload fetch(String user) throws Exception {
        if(!valid(user)) throw new IllegalArgumentException("login");
        // Stop at a known bound. A full page has unknown totals until a final page is seen.
        String url="https://api.github.com/users/"+user+"/repos?type=owner&sort=pushed&direction=desc&per_page=100";
        JSONArray rows=new JSONArray(Http.get(url, 2*1024*1024));
        return packet(rows,user,System.currentTimeMillis());
    }
    static Payload packet(JSONArray rows,String user,long now) throws JSONException {
        if (!valid(user) || rows.length()>100) throw new IllegalArgumentException("repos");
        boolean partial = rows.length()==100;
        JSONArray repos = new JSONArray();
        Set<String> ids = new HashSet<>();
        long stars=0, forks=0;
        StringBuilder detail = new StringBuilder("GitHub  /  "+user);
        for(int i=0;i<rows.length();i++) {
            JSONObject r=rows.getJSONObject(i);
            if (!user.equalsIgnoreCase(r.getJSONObject("owner").getString("login")) ||
                    !Boolean.FALSE.equals(r.get("private"))) throw new IllegalArgumentException("owner");
            String id=required(r.get("name"),100);
            if(!ids.add(id.toLowerCase(Locale.ROOT))) throw new IllegalArgumentException("duplicate");
            long s=integer(r.get("stargazers_count"),0,Integer.MAX_VALUE);
            long f=integer(r.get("forks_count"),0,Integer.MAX_VALUE);
            stars+=s;
            forks+=f;
            if(i>=8) continue;
            Object activity=r.isNull("pushed_at") ? r.opt("updated_at") : r.get("pushed_at");
            Object time=activity instanceof String a ? at(Instant.parse(a).toEpochMilli()) : JSONObject.NULL;
            repos.put(new JSONObject().put("id",id).put("description",optional(r.opt("description"),100))
                    .put("language",optional(r.opt("language"),24)).put("stars",s).put("forks",f)
                    .put("activityAt",time).put("commit",JSONObject.NULL).put("release",JSONObject.NULL));
            detail.append("\n").append(id).append("   ★ ").append(s).append("   Fork ").append(f);
        }
        JSONObject data=new JSONObject().put("state","ready").put("account",user)
                .put("owned",partial?JSONObject.NULL:rows.length()).put("stars",partial?JSONObject.NULL:stars)
                .put("forks",partial?JSONObject.NULL:forks).put("repositories",repos).put("partial",partial);
        return new Payload(Source.GITHUB,envelope("nivea.phone.github","phone",now).put("data",data),
                user+"  ·  "+rows.length()+(partial?"+":"")+" 个公开仓库",
                detail.append("\n按推送时间展示最近 8 个公开仓库。不读取私有仓库。").toString(), now+1800000);
    }
}
