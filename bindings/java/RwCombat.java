import java.lang.foreign.*;
import java.lang.invoke.MethodHandle;
import java.nio.file.Path;
import static java.lang.foreign.ValueLayout.*;

/** 基础生命值/护盾 C ABI；只检查缓冲布局，不在绑定中计算伤害。 */
public final class RwCombat implements AutoCloseable {
    public static final MemoryLayout HEALTH = MemoryLayout.structLayout(
        MemoryLayout.sequenceLayout(8, JAVA_FLOAT), JAVA_INT, JAVA_INT, JAVA_INT);
    public static final MemoryLayout FACTORS = MemoryLayout.sequenceLayout(3, JAVA_FLOAT);
    public static final MemoryLayout RESULT = MemoryLayout.structLayout(JAVA_FLOAT, JAVA_INT);
    public static final MemoryLayout TARGETS = MemoryLayout.sequenceLayout(3, JAVA_INT);
    public static final MemoryLayout TURRET_MOTION = MemoryLayout.sequenceLayout(5, JAVA_FLOAT);
    public static final MemoryLayout TURRET_STATE = MemoryLayout.structLayout(TURRET_MOTION, JAVA_FLOAT, JAVA_FLOAT);
    private final Arena arena = Arena.ofConfined();
    private final SymbolLookup library;
    private final MethodHandle damage, repair, turretTurn;

    private MethodHandle bind(String name, FunctionDescriptor descriptor) {
        return Linker.nativeLinker().downcallHandle(library.find(name).orElseThrow(), descriptor);
    }

    static void verifyLayout(SymbolLookup library) throws Throwable {
        String[] names = {"rw_health_state_size", "rw_damage_factors_size", "rw_damage_result_size", "rw_target_state_size",
            "rw_turret_motion_size", "rw_turret_state_size"};
        MemoryLayout[] layouts = {HEALTH, FACTORS, RESULT, TARGETS, TURRET_MOTION, TURRET_STATE};
        for (int i=0; i<names.length; ++i) {
            var size = Linker.nativeLinker().downcallHandle(library.find(names[i]).orElseThrow(), FunctionDescriptor.of(JAVA_INT));
            if ((int)size.invokeExact() != layouts[i].byteSize()) throw new IllegalStateException("Incompatible health ABI");
        }
    }

    public RwCombat(Path path) throws Throwable {
        try {
            library = SymbolLookup.libraryLookup(path.toAbsolutePath(), arena);
            verifyLayout(library);
            damage = bind("rw_health_damage", FunctionDescriptor.of(JAVA_INT, ADDRESS, JAVA_FLOAT,
                ADDRESS, JAVA_INT, JAVA_INT, ADDRESS));
            repair = bind("rw_health_repair", FunctionDescriptor.of(JAVA_INT, ADDRESS, JAVA_FLOAT, ADDRESS));
            turretTurn = bind("rw_turret_turn", FunctionDescriptor.of(JAVA_INT, ADDRESS, JAVA_FLOAT, JAVA_FLOAT, ADDRESS));
        } catch (Throwable error) {
            arena.close();
            throw error;
        }
    }

    static MemorySegment sized(MemorySegment data, MemoryLayout layout, boolean writable) {
        if (data.byteSize() < layout.byteSize() || !data.isNative() || data.address() % 4 != 0 ||
            (writable && data.isReadOnly())) {
            throw new IllegalArgumentException("Invalid native buffer for " + layout);
        }
        return data;
    }

    static MemorySegment factors(MemorySegment data) {
        return data.equals(MemorySegment.NULL) ? data : sized(data, FACTORS, false);
    }

    private static void check(int status) {
        if (status != 0) throw new IllegalStateException("Health status " + status);
    }

    public void damage(MemorySegment health, float amount, MemorySegment factors,
                       int attackerId, int timeMs, MemorySegment result) throws Throwable {
        check((int)damage.invokeExact(sized(health, HEALTH, true), amount, factors(factors),
            attackerId, timeMs, sized(result, RESULT, true)));
    }

    public void repair(MemorySegment health, float amount, MemorySegment factors) throws Throwable {
        check((int)repair.invokeExact(sized(health, HEALTH, true), amount, factors(factors)));
    }

    /** 转动独立炮塔状态，remainingAngle 接收更新后的剩余角差。 */
    public void turnTurret(MemorySegment state, float target, float delta, MemorySegment remainingAngle) throws Throwable {
        check((int)turretTurn.invokeExact(sized(state, TURRET_MOTION, true), target, delta,
            sized(remainingAngle, JAVA_FLOAT, true)));
    }

    @Override public void close() { arena.close(); }
}
