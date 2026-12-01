package android.graphics;

/** APK 在命中阻挡格时把格坐标写入这个 Android 值对象。 */
public class Point {
    public int x, y;
    public Point() {}
    public Point(int x, int y) { set(x,y); }
    public void set(int x, int y) { this.x=x; this.y=y; }
}
