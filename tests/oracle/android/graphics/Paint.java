package android.graphics;

/** 仅供 APK/JVM 取证的无绘制夹具；不含任何被对比的数学、运动或碰撞逻辑。 */
public class Paint {
    public enum Style { FILL, STROKE, FILL_AND_STROKE }
    public enum Cap { BUTT, ROUND, SQUARE }
    public enum Align { LEFT, CENTER, RIGHT }
    private int color;
    private float textSize, strokeWidth;
    private Typeface typeface;
    public Paint() {}
    public Paint(int flags) {}
    public Paint(Paint other) { set(other); }
    public void set(Paint other) { color=other.color; textSize=other.textSize; strokeWidth=other.strokeWidth; typeface=other.typeface; }
    public void setColor(int value) { color=value; }
    public int getColor() { return color; }
    public void setARGB(int a,int r,int g,int b) { color=(a<<24)|(r<<16)|(g<<8)|b; }
    public void setAlpha(int value) { color=(color&0xffffff)|(value<<24); }
    public int getAlpha() { return color>>>24; }
    public void setStrokeWidth(float value) { strokeWidth=value; }
    public float getStrokeWidth() { return strokeWidth; }
    public void setTextSize(float value) { textSize=value; }
    public float getTextSize() { return textSize; }
    public Typeface setTypeface(Typeface value) { typeface=value; return value; }
    public Typeface getTypeface() { return typeface; }
    public void setStyle(Style value) {}
    public void setStrokeCap(Cap value) {}
    public void setTextAlign(Align value) {}
    public void setAntiAlias(boolean value) {}
    public void setFilterBitmap(boolean value) {}
    public void setDither(boolean value) {}
    public void setSubpixelText(boolean value) {}
    public ColorFilter setColorFilter(ColorFilter value) { return value; }
}
