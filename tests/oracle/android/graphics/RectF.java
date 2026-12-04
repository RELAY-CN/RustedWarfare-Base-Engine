package android.graphics;

/** 为 APK 纯表现路径提供 Android 的矩形包含语义。 */
public class RectF {
    public float left, top, right, bottom;

    public boolean contains(float x, float y) {
        return left < right && top < bottom && x >= left && x < right && y >= top && y < bottom;
    }
}
