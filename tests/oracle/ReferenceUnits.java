import java.io.*;
import java.lang.invoke.*;
import java.lang.reflect.*;
import java.nio.file.*;
import java.util.*;
import org.objectweb.asm.*;
import sun.misc.Unsafe;

/** 在原生单位方法上提供可控的虚方法/字段夹具，不在测试侧实现运动或推开公式。 */
public final class ReferenceUnits implements Opcodes {
    static final Unsafe UNSAFE;
    static {
        try {
            var f = Unsafe.class.getDeclaredField("theUnsafe");
            f.setAccessible(true);
            UNSAFE = (Unsafe)f.get(null);
        } catch (Exception e) { throw new ExceptionInInitializerError(e); }
    }

    static class Loader extends ClassLoader {
        Loader() { super(ReferenceUnits.class.getClassLoader()); }
        Class<?> define(String name, byte[] bytes) { return defineClass(name, bytes, 0, bytes.length); }
    }

    static final Map<String, Field> FIELDS = new HashMap<>();
    static Field field(Class<?> type, String name) throws Exception {
        String key = type.getName() + "#" + name;
        if (FIELDS.containsKey(key)) return FIELDS.get(key);
        for (Class<?> c = type; c != null; c = c.getSuperclass()) {
            try {
                var f = c.getDeclaredField(name);
                f.setAccessible(true);
                FIELDS.put(key, f);
                return f;
            } catch (NoSuchFieldException e) { /* 仅继续沿继承层次定位指定字段。 */ }
        }
        throw new NoSuchFieldException(key);
    }
    static void set(Object o, String name, Object value) throws Exception { field(o.getClass(), name).set(o, value); }
    static Object get(Object o, String name) throws Exception { return field(o.getClass(), name).get(o); }

    static Class<?> fixture(Loader loader, Class<?> parent, String name, Map<String,String> getters) {
        var writer = new ClassWriter(ClassWriter.COMPUTE_MAXS);
        String self = name.replace('.', '/');
        writer.visit(V17, ACC_PUBLIC, self, null, org.objectweb.asm.Type.getInternalName(parent), null);
        Map<String,Method> methods = new LinkedHashMap<>();
        for (Class<?> c = parent; c != null; c = c.getSuperclass())
            for (Method m : c.getDeclaredMethods())
                methods.putIfAbsent(m.getName() + org.objectweb.asm.Type.getMethodDescriptor(m), m);
        Set<String> members = new HashSet<>();
        for (var entry : methods.entrySet()) {
            Method m = entry.getValue();
            String member = getters.get(entry.getKey());
            boolean abstractMethod = Modifier.isAbstract(m.getModifiers());
            if (member == null && !abstractMethod) continue;
            if (Modifier.isFinal(m.getModifiers())) throw new IllegalStateException("final " + m);
            String descriptor = org.objectweb.asm.Type.getMethodDescriptor(m);
            var mv = writer.visitMethod(ACC_PUBLIC, m.getName(), descriptor, null, null);
            mv.visitCode();
            var type = org.objectweb.asm.Type.getReturnType(descriptor);
            if (member != null && !member.equals("noop")) {
                if (members.add(member)) writer.visitField(ACC_PUBLIC, member, type.getDescriptor(), null, null).visitEnd();
                mv.visitVarInsn(ALOAD, 0);
                mv.visitFieldInsn(GETFIELD, self, member, type.getDescriptor());
            } else if (type.getSort() != org.objectweb.asm.Type.VOID) {
                switch (type.getSort()) {
                    case org.objectweb.asm.Type.FLOAT: mv.visitInsn(FCONST_0); break;
                    case org.objectweb.asm.Type.DOUBLE: mv.visitInsn(DCONST_0); break;
                    case org.objectweb.asm.Type.LONG: mv.visitInsn(LCONST_0); break;
                    case org.objectweb.asm.Type.OBJECT:
                    case org.objectweb.asm.Type.ARRAY: mv.visitInsn(ACONST_NULL); break;
                    default: mv.visitInsn(ICONST_0);
                }
            }
            mv.visitInsn(type.getOpcode(IRETURN));
            mv.visitMaxs(0, 0);
            mv.visitEnd();
        }
        writer.visitEnd();
        return loader.define(name, writer.toByteArray());
    }

    final boolean apk;
    final String prefix;
    final Class<?> unitBase, orderable, mobile, engineBase;
    final Class<?> mobileFixture, staticFixture, baseFixture;
    final Object engine;
    final Method collision;
    final MethodHandle movement;
    final Method turn;
    final String[] motionFields;
    final String[] bodyFields;

    ReferenceUnits(boolean apk) throws Exception {
        this.apk = apk;
        prefix = "com.corrodinggames.rts." + (apk ? "zx." : "");
        unitBase = Class.forName(prefix + "game.units." + (apk ? "ce" : "am"));
        orderable = Class.forName(prefix + "game.units." + (apk ? "bp" : "y"));
        mobile = Class.forName(prefix + "game.units." + (apk ? "bn" : "w"));
        engineBase = Class.forName(prefix + "gameFramework." + (apk ? "k" : "l"));
        engine = UNSAFE.allocateInstance(Class.forName(prefix + "game.i"));
        Field singleton = Arrays.stream(engineBase.getDeclaredFields())
            .filter(f -> Modifier.isStatic(f.getModifiers()) && f.getType() == engineBase).findFirst().orElseThrow();
        singleton.setAccessible(true); singleton.set(null, engine);
        var loader = new Loader();
        Map<String,String> overrides = new HashMap<>();
        String unitDesc = org.objectweb.asm.Type.getDescriptor(unitBase);
        overrides.put((apk ? "y" : "z") + "()F", "speed");
        overrides.put((apk ? "B" : "C") + "()F", "accel");
        overrides.put((apk ? "C" : "D") + "()F", "decel");
        overrides.put((apk ? "aK" : "aZ") + "()F", "ys");
        overrides.put((apk ? "z" : "A") + "()F", "turnSpeed");
        overrides.put((apk ? "A" : "B") + "()F", "turnAccel");
        overrides.put((apk ? "bu" : "bN") + "()F", "mass");
        overrides.put(apk ? "bv()I" : "s(" + unitDesc + ")I", "divisor");
        overrides.put("a(" + unitDesc + "F)Z", "handles");
        overrides.put((apk ? "aS" : "bi") + "()Z", "inertia");
        overrides.put((apk ? "aT" : "bj") + "()Z", "strafe");
        overrides.put((apk ? "aU" : "bl") + "()I", "turrets");
        overrides.put((apk ? "aV" : "bm") + "()Z", "turretRotation");
        overrides.put((apk ? "a" : "c") + "(Z)V", "noop");
        if (!apk) overrides.put("bk()Z", "skipOrders");
        mobileFixture = fixture(loader, mobile, "OracleMobile", overrides);
        overrides.put((apk ? "H" : "I") + "()Z", "canMove");
        staticFixture = fixture(loader, orderable, "OracleStatic", overrides);
        baseFixture = fixture(loader, unitBase, "OracleBase", Map.of(
            (apk ? "bu" : "bN") + "()F", "mass",
            apk ? "bv()I" : "s(" + unitDesc + ")I", "divisor",
            "a(" + unitDesc + "F)Z", "handles"));
        collision = orderable.getDeclaredMethod("a", unitBase, float.class, boolean.class);
        collision.setAccessible(true);
        movement = MethodHandles.privateLookupIn(orderable, MethodHandles.lookup())
            .findSpecial(orderable, "a", MethodType.methodType(void.class, float.class), orderable);
        turn = orderable.getDeclaredMethod("a", float.class, float.class, boolean.class, boolean.class);
        motionFields = (apk ? "eq er ce cf cb cc ci cj cg ch speed accel decel ys turnSpeed turnAccel aB ck inertia strafe aA"
                            : "eo ep cc cd bZ ca cg ch ce cf speed accel decel ys turnSpeed turnAccel az ci inertia strafe ay").split(" ");
        bodyFields = (apk ? "eq er cb cc cl mass Y c id bW team excluded leader ag mobile orderable divisor handles last ac"
                          : "eo ep bZ ca cj mass W c id bU team excluded leader ae mobile orderable divisor handles last aa").split(" ");
        Object map = UNSAFE.allocateInstance(Class.forName(prefix + "game.b.b"));
        set(map, "r", 0.05f); set(map, "s", 0.05f);
        set(map, "n", 20); set(map, "o", 20);
        set(engine, apk ? "bI" : "bL", map);
    }

    Object motion(int[] values) throws Exception {
        Object unit = UNSAFE.allocateInstance(mobileFixture);
        for (int i = 0; i < 21; ++i)
            set(unit, motionFields[i], i < 17 ? (Object)Float.intBitsToFloat(values[i]) : values[i] != 0);
        if (!apk) {
            set(unit,"cm",1f); set(unit,"cu",100f); set(unit,"cv",100f);
            set(unit,"cl",1000000f); set(unit,"skipOrders",true);
        } else {
            set(unit,"co",1f); set(unit,"cw",100f); set(unit,"cx",100f);
            set(unit,"cn",1000000f);
            set(unit,"bZ",UNSAFE.allocateInstance(Class.forName(prefix + "game.e")));
        }
        return unit;
    }
    static int[] read(java.util.Scanner input, int count) {
        int[] values = new int[count];
        for (int i = 0; i < count; ++i) values[i] = (int)Long.parseUnsignedLong(input.next(),16);
        return values;
    }
    static void bits(PrintWriter out, Object value) {
        int raw = value instanceof Float ? Float.floatToRawIntBits((Float)value)
            : value instanceof Boolean ? ((Boolean)value ? 1 : 0) : (Integer)value;
        out.printf(Locale.ROOT,"%08x ", raw);
    }

    void bodyLoad(Object unit, int[] v, Object other, int otherId) throws Exception {
        for (int i = 0; i < 8; ++i) {
            if (i >= 6 && !orderable.isInstance(unit)) continue;
            set(unit, bodyFields[i], Float.intBitsToFloat(v[i]));
        }
        set(unit, bodyFields[9], v[9]);
        set(unit, apk ? "bS" : "bQ", v[11] == otherId ? other : null);
        if (orderable.isInstance(unit)) {
            set(unit, apk ? "af" : "ad", v[12] == 0 ? null : v[12] == otherId ? other : unit);
            set(unit, bodyFields[13], v[13] != 0);
        }
        set(unit,"divisor",v[16]); set(unit,"handles",v[17] != 0);
    }

    void run(Path input, Path output) throws Throwable {
        try (var in = new Scanner(input); var out = new PrintWriter(output.toFile(), java.nio.charset.StandardCharsets.UTF_8)) {
            while (in.hasNext()) {
                String operation = in.next();
                if (operation.equals("move") || operation.equals("turn")) {
                    Object unit = motion(read(in, 21));
                    float delta = Float.intBitsToFloat(read(in,1)[0]);
                    int steps = in.nextInt();
                    float target = 0; boolean reverse = false, large = false;
                    if (operation.equals("turn")) {
                        target = Float.intBitsToFloat(read(in,1)[0]);
                        reverse = in.nextInt() != 0; large = in.nextInt() != 0;
                    }
                    for (int s = 0; s < steps; ++s) {
                        float remaining = 0;
                        boolean before = (Boolean)get(unit,motionFields[17]);
                        if (operation.equals("move")) movement.invoke(unit,delta);
                        else remaining = (Float)turn.invoke(unit,delta,target,reverse,large);
                        for (String f : motionFields) bits(out,get(unit,f));
                        if (operation.equals("turn")) {
                            bits(out,remaining);
                            bits(out,before != (Boolean)get(unit,motionFields[17]));
                        }
                        out.println();
                    }
                } else if (operation.equals("pair")) {
                    int[] a = read(in,20), b = read(in,20);
                    float delta = Float.intBitsToFloat(read(in,1)[0]); int tick = in.nextInt();
                    Object first = UNSAFE.allocateInstance(mobileFixture);
                    Object second = UNSAFE.allocateInstance(b[14] != 0 ? mobileFixture : b[15] != 0 ? staticFixture : baseFixture);
                    bodyLoad(first,a,second,b[8]); bodyLoad(second,b,first,a[8]);
                    Object teamA = UNSAFE.allocateInstance(Class.forName(prefix + "game." + (apk ? "e" : "e")));
                    set(first,apk ? "bZ" : "bX",teamA);
                    set(second,apk ? "bZ" : "bX",a[10] == b[10] ? teamA : null);
                    set(engine,apk ? "bu" : "bx",tick);
                    collision.invoke(first,second,delta,false);
                    for (Object unit : new Object[]{first,second}) {
                        bits(out,get(unit,bodyFields[2])); bits(out,get(unit,bodyFields[3]));
                        if (orderable.isInstance(unit)) {
                            Object contact=get(unit,apk ? "ab" : "Z");
                            bits(out,contact == first ? a[8] : contact == second ? b[8] : 0);
                            bits(out,get(unit,bodyFields[19]));
                        } else { bits(out,0); bits(out,0); }
                    }
                    out.println();
                } else if (operation.equals("collect")) {
                    int count = in.nextInt();
                    Object first = UNSAFE.allocateInstance(mobileFixture);
                    int[] a = read(in,20); bodyLoad(first,a,null,0);
                    var ids = new IdentityHashMap<Object,Integer>();
                    for (int i = 0; i < count; ++i) {
                        Object next = UNSAFE.allocateInstance(mobileFixture);
                        int[] b = read(in,20); bodyLoad(next,b,first,a[8]); ids.put(next,b[8]);
                        collision.invoke(first,next,1f,true);
                    }
                    int n = ((Number)get(first,apk ? "aK" : "aI")).intValue(); bits(out,n);
                    Object[] list = (Object[])get(first,apk ? "aL" : "aJ");
                    float[] scores = (float[])get(first,apk ? "aM" : "aK");
                    for (int i = 0; i < 10; ++i) bits(out,list == null || list[i] == null ? 0 : ids.get(list[i]));
                    for (int i = 0; i < 10; ++i) bits(out,scores == null ? 0f : scores[i]);
                    out.println();
                } else throw new IllegalArgumentException(operation);
            }
        }
    }
    public static void main(String[] args) throws Throwable {
        new ReferenceUnits(args[0].equals("apk")).run(Path.of(args[1]),Path.of(args[2]));
    }
}
