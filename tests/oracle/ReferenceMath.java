import java.io.*;
import java.lang.reflect.*;
import java.nio.charset.StandardCharsets;
import java.nio.file.*;
import java.util.*;

/** 直接运行用户本地参考类，输入输出均为位模式；不重写参考公式。 */
public final class ReferenceMath {
    static void verifySource(Class<?> type, Path expected) throws Exception {
        var source = type.getProtectionDomain().getCodeSource();
        if (source == null || !Files.isSameFile(expected, Path.of(source.getLocation().toURI())))
            throw new IllegalStateException("Unexpected bytecode source for " + type.getName() + ": " + source);
    }

    public static void main(String[] args) throws Exception {
        Class<?> math = Class.forName(args[0]);
        verifySource(math, Path.of(args[3]));
        boolean apk = args[0].contains(".zx.");
        Map<String, String> names = Map.ofEntries(
            Map.entry("sin_deg", "j"), Map.entry("cos_deg", "k"),
            Map.entry("sqrt", "a"), Map.entry("abs", apk ? "d" : "c"),
            Map.entry("atan2", apk ? "j" : "i"), Map.entry("approach_zero", "a"),
            Map.entry("approach", "a"), Map.entry("clamp", "b"),
            Map.entry("angle_delta", "c"), Map.entry("distance_sq", "a"),
            Map.entry("distance", "b"), Map.entry("bearing", "d"),
            Map.entry("lerp", apk ? "e" : "f"), Map.entry("floor_int", "f"));
        Map<String, Method> cache = new HashMap<>();
        Class<?> point = Class.forName("android.graphics.PointF");
        Constructor<?> pointConstructor = point.getConstructor(float.class, float.class);
        Method segments = math.getDeclaredMethod("a", point, point, point, point);
        segments.setAccessible(true);
        try (var in = Files.newBufferedReader(Path.of(args[1]), StandardCharsets.UTF_8);
             var out = Files.newBufferedWriter(Path.of(args[2]), StandardCharsets.UTF_8)) {
            String line;
            while ((line = in.readLine()) != null) {
                String[] parts = line.split(" ");
                Object[] values = new Object[parts.length - 1];
                for (int i = 0; i < values.length; ++i)
                    values[i] = Float.intBitsToFloat(Integer.parseUnsignedInt(parts[i + 1], 16));
                int bits;
                if (parts[0].equals("java_int")) bits = (int)(float)(Float)values[0];
                else if (parts[0].equals("segments_intersect")) {
                    Object[] points = new Object[4];
                    for (int i = 0; i < 4; ++i)
                        points[i] = pointConstructor.newInstance(values[i * 2], values[i * 2 + 1]);
                    bits = (Boolean)segments.invoke(null, points) ? 1 : 0;
                }
                else {
                    Method method = cache.get(parts[0]);
                    if (method == null) {
                        Class<?>[] params = new Class<?>[values.length];
                        Arrays.fill(params, float.class);
                        method = math.getDeclaredMethod(names.get(parts[0]), params);
                        method.setAccessible(true);
                        cache.put(parts[0], method);
                    }
                    Object result = method.invoke(null, values);
                    bits = result instanceof Integer ? (Integer)result : Float.floatToRawIntBits((Float)result);
                }
                out.write(String.format(Locale.ROOT, "%08x%n", bits));
            }
        }
    }
}
