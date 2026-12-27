package ink.nivea.music;

import android.content.*;
import android.database.Cursor;
import android.provider.CalendarContract.*;
import android.net.Uri;
import org.json.JSONObject;
import java.io.IOException;
import java.util.*;

final class PhoneCalendar {
    static Map<String,String> choices(ContentResolver resolver) throws IOException {
        Map<String,String> result=new LinkedHashMap<>();
        try(Cursor c=resolver.query(Calendars.CONTENT_URI,
                new String[]{Calendars._ID, Calendars.CALENDAR_DISPLAY_NAME},
                Calendars.VISIBLE+"=1",null,Calendars._ID+" ASC")) {
            if(c==null) throw new IOException("calendars");
            while(c.moveToNext()) result.put(c.getString(0),MusicPacket.clean(c.getString(1),60));
        }
        return result;
    }
    static Payload read(ContentResolver resolver,String selected,Agenda.Query query) throws Exception {
        JSONObject choice=new JSONObject(selected);
        String id=choice.getString("id");
        if(!choice.getString("label").equals(choices(resolver).get(id)))
            throw new IOException("calendar changed");
        long now=System.currentTimeMillis();
        long first=query==null ? Agenda.day(now) : query.first;
        long until=first+(query==null?1:42);
        // Cover both UTC-floating all-day dates and zoned timed events. Intersect
        // again in Agenda so a padded neighbor never leaks into the visible day.
        Uri.Builder uri=Instances.CONTENT_URI.buildUpon();
        ContentUris.appendId(uri,Math.min(Agenda.midnight(first),first*86400000L));
        ContentUris.appendId(uri,Math.max(Agenda.midnight(until),until*86400000L));
        List<Agenda.Event> rows=new ArrayList<>();
        try(Cursor c=resolver.query(uri.build(),new String[]{Instances.EVENT_ID,Instances.TITLE,
                Instances.BEGIN,Instances.END,Instances.ALL_DAY,Instances.STATUS,Instances.SELF_ATTENDEE_STATUS},
                Instances.CALENDAR_ID+"=? AND "+Instances.VISIBLE+"=1",new String[]{id},Instances.BEGIN+" ASC")) {
            if(c==null) throw new IOException("instances");
            while(c.moveToNext()) {
                if(c.getInt(5)==Events.STATUS_CANCELED || c.getInt(6)==Attendees.ATTENDEE_STATUS_DECLINED)
                    continue;
                if(rows.size()>=4096) throw new IOException("limit");
                long begin=c.getLong(2),end=c.getLong(3);
                String title=MusicPacket.clean(c.getString(1),256);
                if(end<=begin) continue; // no positive overlap
                rows.add(new Agenda.Event(c.getLong(0),title.isEmpty()?"未命名日程":title,begin,end,c.getInt(4)==1));
            }
        }
        return Agenda.project(rows,query,now,selected);
    }
}
