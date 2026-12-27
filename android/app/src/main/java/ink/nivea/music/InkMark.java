package ink.nivea.music;

import android.content.Context;
import android.graphics.*;
import android.view.View;

/** Single-stroke symbols share a 24-unit optical grid. The large symbol
 * is the actual phone-to-panel link, never a fictitious battery or RSSI. */
final class InkMark extends View {
    private final Paint p = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Path a = new Path();
    private final Source source;
    private boolean connected;

    InkMark(Context context) { this(context, null); }
    InkMark(Context context, Source s) {
        super(context);
        source = s;
        setImportantForAccessibility(IMPORTANT_FOR_ACCESSIBILITY_NO);
        p.setColor(0xff242424);
        p.setStrokeCap(Paint.Cap.ROUND);
        p.setStrokeJoin(Paint.Join.ROUND);
    }

    void connected(boolean active) {
        if (active == connected) return;
        connected = active;
        invalidate();
    }

    @Override protected void onDraw(Canvas c) {
        p.setStyle(Paint.Style.STROKE);
        p.setStrokeWidth(1.6f);
        if (source == null) {
            c.scale(getWidth()/96f, getHeight()/48f);
            p.setStrokeWidth(2);
            c.drawRoundRect(2,4,24,44,4,4,p);
            c.drawLine(10,39,16,39,p);
            c.drawRoundRect(48,9,94,39,3,3,p);
            c.drawLine(55,17,70,17,p);
            c.drawLine(55,23,64,23,p);
            c.drawLine(55,29,68,29,p);
            p.setStyle(Paint.Style.FILL);
            c.drawCircle(81,24,7,p);
            if (connected) c.drawLine(29,24,43,24,p);
            else for (int x=30;x<44;x+=6) c.drawCircle(x,24,1.4f,p);
            return;
        }
        c.scale(getWidth()/24f, getHeight()/24f);
        switch (source) {
            case MUSIC -> {
                c.drawCircle(12,12,9.25f,p);
                c.drawCircle(12,12,2.1f,p);
                c.drawArc(6,6,18,18,196,50,false,p);
                c.drawArc(6,6,18,18,16,50,false,p);
            }
            case WEATHER -> {
                c.drawCircle(8,8,3.5f,p);
                c.drawLine(8,1.5f,8,2.3f,p);
                c.drawLine(1.5f,8,2.3f,8,p);
                c.drawLine(3.3f,3.3f,4,4,p);
                c.drawLine(12,4,12.7f,3.3f,p);
                a.rewind();
                a.moveTo(6,20);
                a.cubicTo(1,20,1,12,7,12);
                a.cubicTo(8,5,18,5,18.5f,12);
                a.cubicTo(23,12,23,20,18,20);
                a.close();
                p.setStyle(Paint.Style.FILL);
                p.setColor(Color.WHITE);
                c.drawPath(a,p);
                p.setColor(0xff242424);
                p.setStyle(Paint.Style.STROKE);
                c.drawPath(a,p);
            }
            case NEWS -> {
                c.drawRect(3,4,21,20,p);
                c.drawLine(7,8,17,8,p);
                c.drawLine(7,12,11,12,p);
                c.drawLine(7,16,11,16,p);
                c.drawRect(15,12,17,16,p);
            }
            case GITHUB -> {
                c.drawCircle(6,5,2.3f,p);
                c.drawCircle(6,19,2.3f,p);
                c.drawCircle(18,6,2.3f,p);
                c.drawLine(6,7.5f,6,16.5f,p);
                a.rewind();
                a.moveTo(18,8.4f);
                a.cubicTo(18,16,7,10,6,16);
                c.drawPath(a,p);
            }
            case CALENDAR -> {
                c.drawRoundRect(3,5,21,21,2,2,p);
                c.drawLine(3,10,21,10,p);
                c.drawLine(8,3,8,7,p);
                c.drawLine(16,3,16,7,p);
                c.drawLine(8,15,11,15,p);
            }
            case QUOTA -> {
                c.drawArc(2,4,22,24,154,232,false,p);
                c.drawLine(3,18.5f,21,18.5f,p);
                c.drawLine(12,14,16,9,p);
                c.drawCircle(12,14,1.4f,p);
            }
            default -> { }
        }
    }
}
