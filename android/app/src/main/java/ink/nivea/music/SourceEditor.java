package ink.nivea.music;

import android.Manifest;
import android.app.*;
import android.content.*;
import android.content.pm.PackageManager;
import android.net.Uri;
import android.provider.Settings;
import android.text.*;
import android.view.*;
import android.widget.*;
import org.json.*;
import java.util.*;
import java.util.concurrent.*;
import java.util.function.Consumer;

/** Settings stay on this phone. No account secrets, embedded browser or broad
 * storage access. All overlays use native focus, font sizing and back gestures. */
final class SourceEditor implements AutoCloseable {
    private static final int CALENDAR = 73, DOCUMENT = 74, RSS = 75;
    private final Activity a;
    private final Runnable refresh;
    private final ExecutorService io = Executors.newFixedThreadPool(2);
    private final EnumSet<Source> pending = EnumSet.noneOf(Source.class);
    private final EnumMap<Source,Payload> examples = new EnumMap<>(Source.class);
    private final EnumMap<Source,String> errors = new EnumMap<>(Source.class);
    private boolean closed;
    private AlertDialog busy;
    private Future<?> foreground;
    private int generation;

    SourceEditor(Activity activity, Runnable render) { a=activity; refresh=render; }

    static String label(Source s, String v) {
        if (v == null) return switch(s) {
            case MUSIC -> "手机播放器";
            case WEATHER -> "选择城市";
            case NEWS -> "选择新闻源";
            case GITHUB -> "公开仓库";
            case CALENDAR -> "选择日历";
            case QUOTA -> "选择电脑快照";
            default -> "";
        };
        try {
            return switch(s) {
                case WEATHER -> new JSONObject(v).getString("name");
                case NEWS -> v.startsWith("content://") ? "本地 RSS 文件" : Integer.bitCount(Integer.parseInt(v))+" 个新闻源";
                case GITHUB -> v;
                case CALENDAR -> new JSONObject(v).getString("label");
                case QUOTA -> "仅转发有效快照";
                case MUSIC -> "跟随播放器";
                default -> "";
            };
        } catch (Exception ex) { return "请重新选择"; }
    }

    String summary(Source s,String v) {
        if (MusicService.enabled && v != null) return MusicService.line(s);
        if (pending.contains(s)) return "读取中";
        if (errors.containsKey(s)) return errors.get(s);
        Payload p=examples.get(s);
        if (p!=null && v!=null) return p.expires>System.currentTimeMillis() ? p.summary : "预览已过期";
        return label(s,v);
    }

    private static String about(Source s) {
        return switch(s) {
            case MUSIC -> "同步曲名、歌手、播放器和播放状态。读取媒体会话需要通知使用权，不读取通知正文，不传输音频。";
            case WEATHER -> "手动选择城市。Open-Meteo 提供实况及五日预报，不需要手机定位。墨水屏固定城市时须选择相同地点。";
            case NEWS -> "从所选媒体获取最多 20 条标题和摘要。也可选择公开 RSS 文件，仅读取 1 MB 以内的文件，按修改时间标记缓存。";
            case GITHUB -> "按公开用户名读取最近更新的仓库。不需要令牌。直连显示需要配套固件。";
            case CALENDAR -> "仅同步选定日历的日期、时间和标题，按北京时间显示。直连月历需要配套固件并启用设备日历。";
            case QUOTA -> "请选择电脑导出的 nivea-quota.json。按原始采集时间标记为缓存，超过 10 分钟只供查看。请勿选择账号或密钥文件。";
            default -> "";
        };
    }
    void open(Source s) {
        boolean running=MusicService.enabled;
        String value=new Selection(a).get(s);
        boolean file=s==Source.NEWS && value!=null && value.startsWith("content://");
        String text=(file?"本地 RSS · 45 分钟检查":s.caption)+"\n\n"+about(s);
        Payload p=running ? MusicService.preview(s) : examples.get(s);
        if (value!=null) {
            text+="\n\n"+summary(s,value);
            if (running && !MusicService.receipt(s).isEmpty())
                text+="\n最近回执   "+MusicService.receipt(s)+"（收到数据，显示以屏幕为准）";
            if (s==Source.MUSIC && running && MusicService.visible!=null) {
                MusicPacket.Track t=MusicService.visible;
                text+="\n"+t.artist+"\n"+t.provider;
            }
            if (p!=null) {
                if(p.expires<=System.currentTimeMillis()) text+="\n已过期 · 不发送";
                text+="\n\n"+p.detail;
            }
        }
        AlertDialog.Builder b = new AlertDialog.Builder(a).setTitle(s.title);
        if (running) {
            b.setMessage(text+"\n\n停止同步后可更改来源。").setPositiveButton("关闭",null).show();
            return;
        }
        b.setMessage(text);
        if (value==null) {
            b.setNegativeButton("取消",null).setPositiveButton(s==Source.MUSIC?"启用":"选择",(d,i)->configure(s));
        } else {
            b.setNeutralButton("停用",(d,i)->save(s,""));
            if (s==Source.MUSIC) {
                b.setPositiveButton("完成",null);
                if (!MusicService.canListen(a)) b.setNegativeButton("去授权",(d,i)->{
                    try { a.startActivity(new Intent(Settings.ACTION_NOTIFICATION_LISTENER_SETTINGS)); }
                    catch(ActivityNotFoundException err) { notice("请在系统设置中打开通知使用权。"); }
                });
            } else {
                b.setNegativeButton("更换",(d,i)->configure(s));
                b.setPositiveButton("预览",(d,i)->preview(s,value));
            }
        }
        b.show();
    }
    private void notice(String msg) {
        if (!closed && !a.isFinishing())
            new AlertDialog.Builder(a).setMessage(msg).setPositiveButton("好",null).show();
    }
    private void save(Source s, String v) {
        if (closed || MusicService.enabled) return;
        String old=new Selection(a).get(s);
        if ((s==Source.QUOTA || s==Source.NEWS) && old!=null && old.startsWith("content://") && !old.equals(v)) {
            try { a.getContentResolver().releasePersistableUriPermission(Uri.parse(old),
                    Intent.FLAG_GRANT_READ_URI_PERMISSION); }
            catch (SecurityException ignored) { /* permission already revoked */ }
        }
        if (!v.equals(old)) Collectors.publicData.forget(s);
        Selection.prefs(a).edit().putString(s.name(),v).apply();
        errors.remove(s);
        examples.remove(s);
        refresh.run();
    }
    private void configure(Source s) {
        switch(s) {
            case MUSIC -> save(s,"on");
            case NEWS -> feeds();
            case WEATHER, GITHUB -> text(s);
            case CALENDAR -> {
                if (a.checkSelfPermission(Manifest.permission.READ_CALENDAR)==PackageManager.PERMISSION_GRANTED)
                    calendars();
                else a.requestPermissions(new String[]{Manifest.permission.READ_CALENDAR},CALENDAR);
            }
            case QUOTA -> chooseFile(DOCUMENT);
            default -> { }
        }
    }
    private void chooseFile(int code) {
        Intent file=new Intent(Intent.ACTION_OPEN_DOCUMENT).addCategory(Intent.CATEGORY_OPENABLE)
                .setType("*/*").addFlags(Intent.FLAG_GRANT_READ_URI_PERMISSION|Intent.FLAG_GRANT_PERSISTABLE_URI_PERMISSION);
        try { a.startActivityForResult(file,code); }
        catch (ActivityNotFoundException missing) { notice("当前系统没有文件选择器。"); }
    }
    boolean permission(int request) {
        if(request!=CALENDAR) return false;
        if (a.checkSelfPermission(Manifest.permission.READ_CALENDAR)==PackageManager.PERMISSION_GRANTED) calendars();
        else notice("未取得日历读取权限，其他来源仍可使用。");
        return true;
    }
    void document(int request,int result,Intent intent) {
        if ((request!=DOCUMENT && request!=RSS) || result!=Activity.RESULT_OK || intent==null || MusicService.enabled) return;
        Uri file=intent.getData();
        if (file==null || !"content".equals(file.getScheme())) { notice("请选择可读取的文件。"); return; }
        String value=file.toString();
        Source s=request==DOCUMENT?Source.QUOTA:Source.NEWS;
        run("校验文件", ()->Collectors.read(a.getContentResolver(),s,value,null),p-> {
            try { a.getContentResolver().takePersistableUriPermission(file,Intent.FLAG_GRANT_READ_URI_PERMISSION); }
            catch (SecurityException denied) { notice("该文件不支持持续读取，请另选文件。"); return; }
            save(s,value);
            examples.put(s,p);
            refresh.run();
            open(s);
        },e->notice(s==Source.NEWS?"请选择带有修改时间的有效 RSS 或 Atom 文件。":Collectors.issue(s,e)));
    }
    private void preview(Source s,String v) {
        if(pending.contains(s)) return;
        pending.add(s);
        run("读取"+s.title,()->Collectors.read(a.getContentResolver(),s,v,null),p->{
            examples.put(s,p);
            errors.remove(s);
            refresh.run();
            open(s);
        },e->{
            errors.put(s,Collectors.issue(s,e));
            refresh.run();
            notice(errors.get(s));
        });
    }
    private <T> void run(String title,Callable<T> task,Consumer<T> success,Consumer<Exception> error) {
        int id=++generation;
        busy=new AlertDialog.Builder(a).setMessage(title+"…").setNegativeButton("取消",(d,i)->cancel()).create();
        busy.setOnCancelListener(d->cancel());
        busy.show();
        foreground=io.submit(()->{
            try {
                T result=task.call();
                a.runOnUiThread(()->{ if (finish(id)) success.accept(result); });
            } catch(Exception e) {
                a.runOnUiThread(()->{ if (finish(id)) error.accept(e); });
            }
        });
    }
    private boolean finish(int id) {
        if (closed || id!=generation || a.isFinishing()) return false;
        pending.clear();
        if (busy!=null) busy.dismiss();
        busy=null; foreground=null;
        return !MusicService.enabled;
    }
    private void cancel() {
        ++generation;
        if (foreground!=null) foreground.cancel(true);
        pending.clear();
        busy=null;
        if (!closed) refresh.run();
    }
    private void calendars() {
        run("读取日历",()->PhoneCalendar.choices(a.getContentResolver()),items->{
            if(items.isEmpty()) { notice("此手机没有可见日历。"); return; }
            List<String> ids=new ArrayList<>(items.keySet());
            String[] labels=items.values().toArray(new String[0]);
            for(int i=0;i<labels.length;i++) if(Collections.frequency(items.values(),labels[i])>1)
                labels[i]+="  ·  "+ids.get(i);
            new AlertDialog.Builder(a).setTitle("选择日历").setItems(labels,(d,i)-> {
                String id=ids.get(i);
                try {
                    save(Source.CALENDAR,new JSONObject().put("id",id).put("label",items.get(id)).toString());
                } catch (JSONException e) { notice("无法保存所选日历。"); }
            }).setNegativeButton("取消",null).show();
        },e->notice("无法读取日历，请检查权限。"));
    }
    private void feeds() {
        int m=News.ALL;
        String old=new Selection(a).get(Source.NEWS);
        if(old!=null) try { m=Integer.parseInt(old); } catch(NumberFormatException ignored) { }
        String[] names=new String[News.FEEDS.length];
        boolean[] chosen=new boolean[names.length];
        for(int i=0;i<names.length;i++) {
            names[i]=News.FEEDS[i].name;
            chosen[i]=(m&(1<<i))!=0;
        }
        new AlertDialog.Builder(a).setTitle("新闻来源")
                .setNeutralButton("RSS 文件",(d,i)->chooseFile(RSS))
                .setMultiChoiceItems(names,chosen,(d,i,yes)->chosen[i]=yes)
                .setNegativeButton("取消",null).setPositiveButton("保存",(d,j)->{
                    int bits=0;
                    for(int i=0;i<chosen.length;i++) if(chosen[i]) bits|=1<<i;
                    save(Source.NEWS,bits==0?"":Integer.toString(bits));
                }).show();
    }
    private void text(Source s) {
        boolean city=s==Source.WEATHER;
        EditText field=new EditText(a);
        field.setSingleLine(true);
        field.setInputType(InputType.TYPE_CLASS_TEXT | InputType.TYPE_TEXT_FLAG_NO_SUGGESTIONS);
        field.setFilters(new InputFilter[]{new InputFilter.LengthFilter(city?80:39)});
        field.setHint(city?"输入城市名":"例如 octocat");
        field.setContentDescription(city?"城市名":"GitHub 公开用户名");
        String old=new Selection(a).get(s);
        if(old!=null) { field.setText(label(s,old)); field.selectAll(); }
        int space=Math.round(24*a.getResources().getDisplayMetrics().density);
        AlertDialog dialog=new AlertDialog.Builder(a).setTitle(city?"选择城市":"GitHub 公开用户")
                .setNegativeButton("取消",null).setPositiveButton(city?"搜索":"保存",null).create();
        dialog.setView(field,space,space/2,space,0);
        dialog.show();
        dialog.getButton(AlertDialog.BUTTON_POSITIVE).setOnClickListener(v->{
            String term=field.getText().toString().trim();
            if(city && term.codePointCount(0,term.length())<2) { field.setError("请输入至少两个字");return; }
            if(!city && !GitHub.valid(term)) { field.setError("只填写公开用户名，无需网址或密钥");return; }
            dialog.dismiss();
            if(!city) { save(Source.GITHUB,term); return; }
            run("查找城市",()->Weather.cities(term),rows->{
                if(rows.isEmpty()) { notice("没有找到该城市，可尝试拼音或英文名。"); return; }
                String[] names=new String[rows.size()];
                for(int i=0;i<names.length;i++) {
                    JSONObject row=rows.get(i);
                    names[i]=row.optString("name")+"   "+row.optString("area");
                }
                new AlertDialog.Builder(a).setTitle("选择城市").setItems(names,
                        (d,i)->save(Source.WEATHER,rows.get(i).toString())).setNegativeButton("取消",null).show();
            },err->notice("暂时无法查找城市，请检查网络。"));
        });
    }

    @Override public void close() {
        closed=true;
        if(busy!=null) busy.dismiss();
        cancel();
        io.shutdownNow();
        examples.clear();
    }
}
