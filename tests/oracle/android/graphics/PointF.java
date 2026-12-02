package android.graphics;

/** JVM 夹具只提供 Android 点的数据布局，不替换游戏几何算法。 */
public class PointF {
    public float x, y;
    public PointF() {}
    public PointF(float x, float y) { this.x = x; this.y = y; }
    public void set(float x, float y) { this.x = x; this.y = y; }
    public void set(PointF other) { x = other.x; y = other.y; }
    public void offset(float dx, float dy) { x += dx; y += dy; }
}
