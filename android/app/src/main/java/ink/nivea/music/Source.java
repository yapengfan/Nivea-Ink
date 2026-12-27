package ink.nivea.music;

enum Source {
    MUSIC("音乐", "20 秒采集 · 15 秒发布", 0),
    WEATHER("天气", "Open-Meteo · 15 分钟", 15 * 60),
    NEWS("新闻", "RSS · 45 分钟", 45 * 60),
    GITHUB("GitHub", "公开仓库 · 15 分钟", 15 * 60),
    CALENDAR("日程", "手机日历 · 5 分钟", 5 * 60),
    QUOTA("Codex 额度", "电脑快照 · 2 分钟检查", 2 * 60),
    RANGE("月历", "按屏幕请求读取", 60);

    final String title, caption;
    final long period;
    Source(String title, String caption, int seconds) {
        this.title = title;
        this.caption = caption;
        period = seconds * 1000L;
    }
    boolean needsAdapter() { return this == GITHUB || this == CALENDAR || this == RANGE; }
}
