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

    /** 只实现具体单位类型必须提供的发射回调，何时调用由原版普通单位决定。 */
    public interface Fire {
        void fire(Object source, Object target, int slot) throws Exception;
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
        return fixture(loader,parent,name,getters,false);
    }

    static Class<?> fixture(Loader loader, Class<?> parent, String name, Map<String,String> getters, boolean indexed) {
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
            if ("fire".equals(member)) {
                String callback = org.objectweb.asm.Type.getInternalName(Fire.class);
                String fieldType = org.objectweb.asm.Type.getDescriptor(Fire.class);
                writer.visitField(ACC_PUBLIC, member, fieldType, null, null).visitEnd();
                mv.visitVarInsn(ALOAD, 0);
                mv.visitFieldInsn(GETFIELD, self, member, fieldType);
                mv.visitVarInsn(ALOAD, 0);
                mv.visitVarInsn(ALOAD, 1);
                mv.visitVarInsn(ILOAD, 2);
                mv.visitMethodInsn(INVOKEINTERFACE, callback, "fire", "(Ljava/lang/Object;Ljava/lang/Object;I)V", true);
            } else if (member != null && !member.equals("noop")) {
                String fieldType = (indexed ? "[" : "") + type.getDescriptor();
                if (members.add(member)) writer.visitField(ACC_PUBLIC, member, fieldType, null, null).visitEnd();
                mv.visitVarInsn(ALOAD, 0);
                mv.visitFieldInsn(GETFIELD, self, member, fieldType);
                if (indexed) {
                    // 原版按槽查询类型参数。第一个 int 参数就是槽索引，计算仍由真实单位执行。
                    if (!descriptor.startsWith("(I")) throw new IllegalArgumentException("Expected slot index on " + m);
                    mv.visitVarInsn(ILOAD, 1);
                    mv.visitInsn(type.getOpcode(IALOAD));
                }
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
    final Class<?> mobileFixture, staticFixture, baseFixture, driveFixture;
    final Object engine;
    final Method collision;
    final MethodHandle movement;
    final Method turn;
    final String[] motionFields;
    final String[] bodyFields;

    ReferenceUnits(boolean apk, Path jar) throws Exception {
        this.apk = apk;
        prefix = ReferenceMath.packagePrefix(apk, jar);
        unitBase = Class.forName(prefix + "game.units." + (apk ? "ce" : "am"));
        orderable = Class.forName(prefix + "game.units." + (apk ? "bp" : "y"));
        mobile = Class.forName(prefix + "game.units." + (apk ? "bn" : "w"));
        engineBase = Class.forName(prefix + "gameFramework." + (apk ? "k" : "l"));
        for (Class<?> type : new Class<?>[]{unitBase, orderable, mobile, engineBase})
            ReferenceMath.verifySource(type, jar);
        engine = UNSAFE.allocateInstance(Class.forName(prefix + "game.i"));
        Field singleton = Arrays.stream(engineBase.getDeclaredFields())
            .filter(f -> Modifier.isStatic(f.getModifiers()) && f.getType() == engineBase).findFirst().orElseThrow();
        singleton.setAccessible(true); singleton.set(null, engine);
        var loader = new Loader();
        Map<String,String> overrides = new HashMap<>();
        String unitDesc = org.objectweb.asm.Type.getDescriptor(unitBase);
        Class<?> moveType = Class.forName(prefix + "game.units." + (apk ? "cg" : "ao"));
        overrides.put((apk ? "g" : "h") + "()" + org.objectweb.asm.Type.getDescriptor(moveType), "moveType");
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
        overrides.put((apk ? "H" : "I") + "()Z", "canMove");
        overrides.put((apk ? "h" : "i") + "()Z", "airborne");
        overrides.put("Q()Z", "submerged");
        if (!apk) overrides.put("bk()Z", "skipOrders");
        mobileFixture = fixture(loader, mobile, "OracleMobile", overrides);
        var driveOverrides = new HashMap<>(overrides);
        driveOverrides.put((apk ? "aM" : "bc")+"()F","reverseSpeed");
        driveOverrides.put((apk ? "aL" : "ba")+"()F","bearingScale");
        driveOverrides.put((apk ? "D" : "E")+"()Z","aimStrafe");
        if (!apk) driveOverrides.put("aY()Z","alignFirst");
        driveFixture = fixture(loader,mobile,"OracleDriver",driveOverrides);
        staticFixture = fixture(loader, orderable, "OracleStatic", overrides);
        Map<String,String> baseOverrides = new HashMap<>();
        baseOverrides.put((apk ? "bu" : "bN") + "()F", "mass");
        baseOverrides.put(apk ? "bv()I" : "s(" + unitDesc + ")I", "divisor");
        baseOverrides.put("a(" + unitDesc + "F)Z", "handles");
        baseOverrides.put((apk ? "h" : "i") + "()Z", "airborne");
        baseOverrides.put("Q()Z", "submerged");
        baseFixture = fixture(loader, unitBase, "OracleBase", baseOverrides);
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
        set(unit,"canMove",true);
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

    void bodyLoad(Object unit, int[] v, Map<Integer,Object> objects) throws Exception {
        for (int i = 0; i < 8; ++i) {
            if (i >= 6 && !orderable.isInstance(unit)) continue;
            set(unit, bodyFields[i], Float.intBitsToFloat(v[i]));
        }
        set(unit, bodyFields[9], v[9]);
        set(unit, apk ? "bS" : "bQ", objects.get(v[11]));
        if (orderable.isInstance(unit)) {
            set(unit, apk ? "af" : "ad", objects.get(v[12]));
            set(unit, bodyFields[13], v[13] != 0);
            set(unit, apk ? "ab" : "Z", objects.get(v[18]));
            set(unit, bodyFields[19], v[19]);
        }
        set(unit,"divisor",v[16]); set(unit,"handles",v[17] != 0);
    }

    final class Bodies {
        final Object[] units;
        final IdentityHashMap<Object,Integer> ids = new IdentityHashMap<>();
        Bodies(int[][] values) throws Exception {
            units = new Object[values.length];
            var objects = new HashMap<Integer,Object>();
            var teams = new HashMap<Integer,Object>();
            for (int i = 0; i < values.length; ++i) {
                int[] v = values[i];
                units[i] = UNSAFE.allocateInstance(v[14] != 0 ? mobileFixture : v[15] != 0 ? staticFixture : baseFixture);
                if (objects.put(v[8], units[i]) != null) throw new IllegalArgumentException("duplicate ID");
            }
            for (int[] v : values) for (int index : new int[]{11,12,18}) {
                int id = v[index];
                if (id != 0 && !objects.containsKey(id)) objects.put(id, UNSAFE.allocateInstance(mobileFixture));
            }
            for (var entry : objects.entrySet()) ids.put(entry.getValue(), entry.getKey());
            for (int i = 0; i < values.length; ++i) {
                bodyLoad(units[i], values[i], objects);
                int team = values[i][10];
                if (!teams.containsKey(team)) teams.put(team, UNSAFE.allocateInstance(Class.forName(prefix + "game.e")));
                set(units[i], apk ? "bZ" : "bX", teams.get(team));
            }
        }
        void contact(PrintWriter out, Object unit) throws Exception {
            bits(out,get(unit,bodyFields[2])); bits(out,get(unit,bodyFields[3]));
            if (orderable.isInstance(unit)) {
                Object last = get(unit,apk ? "ab" : "Z");
                bits(out,last == null ? 0 : ids.get(last));
                bits(out,get(unit,bodyFields[19]));
            } else { bits(out,0); bits(out,0); }
        }
        void neighbors(PrintWriter out, Object unit) throws Exception {
            bits(out,((Number)get(unit,apk ? "aK" : "aI")).intValue());
            Object[] list = (Object[])get(unit,apk ? "aL" : "aJ");
            float[] scores = (float[])get(unit,apk ? "aM" : "aK");
            for (int i = 0; i < 10; ++i) bits(out,list == null || list[i] == null ? 0 : ids.get(list[i]));
            for (int i = 0; i < 10; ++i) bits(out,scores == null ? 0f : scores[i]);
        }
    }

    void scene(Scanner in, PrintWriter out) throws Throwable {
        int count = in.nextInt(), steps = in.nextInt();
        float delta = Float.intBitsToFloat(read(in,1)[0]); int tick = in.nextInt();
        int[][] values = new int[count][];
        Object[] motions = new Object[count];
        for (int i = 0; i < count; ++i) {
            values[i] = read(in,20);
            motions[i] = motion(read(in,21));
        }
        Bodies scene = new Bodies(values);
        for (int step = 0; step < steps; ++step) {
            set(engine,apk ? "bu" : "bx",tick + step);
            for (Object unit : scene.units) set(unit,apk ? "aK" : "aI",(byte)0);
            for (Object first : scene.units) for (Object second : scene.units)
                if (first != second) collision.invoke(first,second,delta,true);
            for (Object first : scene.units) {
                int n = ((Number)get(first,apk ? "aK" : "aI")).intValue();
                Object[] list = (Object[])get(first,apk ? "aL" : "aJ");
                for (int j = 0; j < n; ++j) collision.invoke(first,list[j],delta,false);
            }
            for (int i = 0; i < count; ++i) {
                Object unit = scene.units[i], m = motions[i];
                scene.contact(out,unit);
                // 显式组合两个内核阶段；外部调度/订单状态不参与此夹具。
                for (int j = 0; j < 4; ++j) set(m,motionFields[j < 2 ? j : j + 2],get(unit,bodyFields[j]));
                movement.invoke(m,delta);
                for (int j = 0; j < 4; ++j) set(unit,bodyFields[j],get(m,motionFields[j < 2 ? j : j + 2]));
                for (String f : motionFields) bits(out,get(m,f));
                scene.neighbors(out,unit);
            }
            out.println();
        }
    }

    void drive(Scanner in, PrintWriter out) throws Exception {
        Object unit = UNSAFE.allocateInstance(driveFixture);
        int[] s=read(in,21), input=read(in,7);
        for (int i=0;i<21;++i) set(unit,motionFields[i],i<17 ? (Object)Float.intBitsToFloat(s[i]) : s[i]!=0);
        float x=Float.intBitsToFloat(input[0]), y=Float.intBitsToFloat(input[1]);
        int flags=input[6], count=input[4];
        set(unit,"reverseSpeed",Float.intBitsToFloat(input[2])); set(unit,"bearingScale",Float.intBitsToFloat(input[3]));
        set(unit,apk ? "ay" : "aw",count);
        String nodes=apk ? "ax" : "av";
        set(unit,nodes,java.lang.reflect.Array.newInstance(field(orderable,nodes).getType().getComponentType(),120));
        set(unit,apk ? "aj" : "ah",(short)input[5]);
        set(unit,apk ? "ag" : "ae",(flags&2)!=0);
        if ((flags&4)!=0) set(unit,apk ? "af" : "ad",unit);
        if (!apk) { set(unit,"alignFirst",(flags&16)!=0); set(unit,"v",count); }
        set(unit,"aimStrafe",(flags&32)!=0);
        if ((flags&32)!=0) set(unit,apk ? "T" : "R",unit);
        if ((flags&64)!=0) {
            Object contact=UNSAFE.allocateInstance(mobileFixture);
            set(contact,motionFields[0],x); set(contact,motionFields[1],y);
            set(unit,apk ? "ab" : "Z",contact);
            set(unit,apk ? "ac" : "aa",get(engine,apk ? "bu" : "bx"));
        }
        Object steering=UNSAFE.allocateInstance(Class.forName(prefix+"game.units."+(apk ? "bv" : "ad")));
        set(steering,"e",x); set(steering,"f",y); set(steering,"c",(flags&8)!=0);
        set(steering,"b",(flags&1)!=0); set(unit,apk ? "i" : "k",(flags&1)!=0);
        String previousTime=apk ? "Z" : "X";
        set(unit,previousTime,-1f);
        var method=orderable.getDeclaredMethod("a",float.class,steering.getClass(),
            Class.forName(prefix+"game.units."+(apk ? "en" : "au")),boolean.class);
        method.setAccessible(true);
        method.invoke(unit,Float.intBitsToFloat(read(in,1)[0]),steering,null,true);
        for (String name:motionFields) bits(out,get(unit,name));
        bits(out,(float)get(unit,previousTime)!=-1f);
        out.println();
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
                } else if (operation.equals("drive")) {
                    drive(in,out);
                } else if (operation.equals("pair")) {
                    int[] a = read(in,20), b = read(in,20);
                    float delta = Float.intBitsToFloat(read(in,1)[0]); int tick = in.nextInt();
                    Bodies pair = new Bodies(new int[][]{a,b});
                    Object first = pair.units[0], second = pair.units[1];
                    set(engine,apk ? "bu" : "bx",tick);
                    collision.invoke(first,second,delta,false);
                    pair.contact(out,first); pair.contact(out,second);
                    out.println();
                } else if (operation.equals("collect")) {
                    int count = in.nextInt();
                    int[][] values = new int[count+1][];
                    for (int i = 0; i <= count; ++i) values[i] = read(in,20);
                    Bodies scene = new Bodies(values);
                    for (int i = 1; i <= count; ++i) collision.invoke(scene.units[0],scene.units[i],1f,true);
                    scene.neighbors(out,scene.units[0]);
                    out.println();
                } else if (operation.equals("scene")) {
                    scene(in,out);
                } else throw new IllegalArgumentException(operation);
            }
        }
    }
    public static void main(String[] args) throws Throwable {
        new ReferenceUnits(args[0].equals("apk"),Path.of(args[3])).run(Path.of(args[1]),Path.of(args[2]));
    }
}
