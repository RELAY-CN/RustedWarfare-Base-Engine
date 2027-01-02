import java.lang.foreign.*;
import java.lang.invoke.MethodHandle;
import java.nio.file.Path;
import static java.lang.foreign.ValueLayout.*;

/** 生命、炮塔、武器与在途投射物 C ABI。 */
public final class RwCombat implements AutoCloseable {
    public static final MemoryLayout HEALTH = MemoryLayout.structLayout(
        MemoryLayout.sequenceLayout(8, JAVA_FLOAT), JAVA_INT, JAVA_INT, JAVA_INT);
    public static final MemoryLayout FACTORS = MemoryLayout.sequenceLayout(3, JAVA_FLOAT);
    public static final MemoryLayout RESULT = MemoryLayout.structLayout(JAVA_FLOAT, JAVA_INT);
    public static final MemoryLayout TARGETS = MemoryLayout.sequenceLayout(3, JAVA_INT);
    /** 四个类别、关系和许可字，随后为基础武器射程与攻击模式。 */
    public static final MemoryLayout TARGET_PROFILE = MemoryLayout.structLayout(
        JAVA_INT, JAVA_INT, JAVA_INT, JAVA_INT, JAVA_FLOAT, JAVA_INT);
    public static final int TARGET_ATTACK_ENABLED=1, TARGET_SEARCH_ENABLED=2, TARGET_RANGE_LIMITED=4,
        TARGET_UNTARGETABLE=8, TARGET_TEAM_MASK=16;
    public static final int ATTACK_ONLY_IN_RANGE=0, ATTACK_OUT_OF_RANGE=1, ATTACK_RETURN_FIRE=2,
        ATTACK_HOLD_FIRE=3, ATTACK_GUARD_AREA=4, ATTACK_AGGRESSIVE=5;
    public static final MemoryLayout TURRET_MOTION = MemoryLayout.sequenceLayout(5, JAVA_FLOAT);
    public static final MemoryLayout TURRET_STATE = MemoryLayout.structLayout(TURRET_MOTION, JAVA_FLOAT, JAVA_FLOAT);
    /** 逐槽计时与瞄准参数，最后两个字为关联槽索引和标志。 */
    public static final MemoryLayout TURRET_RUNTIME = MemoryLayout.structLayout(
        MemoryLayout.sequenceLayout(11, JAVA_FLOAT), JAVA_INT, JAVA_INT);
    public static final int TURRET_RETURN_TO_IDLE=1, TURRET_ALIGNED=2;
    /** 预热、预热阈值、消退、额外装填、炮管、散布、弹速、寿命、伤害、标志。 */
    public static final MemoryLayout WEAPON_STATE = MemoryLayout.structLayout(
        MemoryLayout.sequenceLayout(9,JAVA_FLOAT), JAVA_INT);
    public static final int WEAPON_ENABLED=1, WEAPON_CONTINUOUS_WARMUP=2, WEAPON_ALTERNATE=4;
    /** 散布计数、累计伤害、击杀数和生命变化量的衰减计时。 */
    public static final MemoryLayout COMBAT_STATS = MemoryLayout.structLayout(JAVA_INT,JAVA_FLOAT,JAVA_INT,JAVA_FLOAT);
    /** 发射者、目标、炮塔索引，后接位置、高度、方向、偏移、速度、寿命、弹龄与伤害。 */
    public static final MemoryLayout PROJECTILE_STATE = MemoryLayout.structLayout(
        JAVA_INT, JAVA_INT, JAVA_INT, MemoryLayout.sequenceLayout(10,JAVA_FLOAT));
    /** 目标速度、加速度、起飞阈值、顶点高度、升降速度、重选半径、前探距离、飞行标志。 */
    public static final MemoryLayout PROJECTILE_FLIGHT = MemoryLayout.structLayout(
        MemoryLayout.sequenceLayout(7,JAVA_FLOAT), JAVA_INT);
    public static final int FLIGHT_BALLISTIC=1, FLIGHT_RETARGET=2, FLIGHT_AT_PEAK=4;
    /** 类别掩码、弹种标志、初速、寿命、伤害与飞行参数。 */
    public static final MemoryLayout WEAPON_AMMO = MemoryLayout.structLayout(
        JAVA_INT, JAVA_INT, JAVA_FLOAT, JAVA_FLOAT, JAVA_FLOAT, PROJECTILE_FLIGHT);
    public static final int AMMO_ENABLED=1, AMMO_FROM_CENTER=2, AMMO_NO_AIM_OFFSET=4;
    /** 范围伤害、最大半径、最小半径、持续时间与标志。 */
    public static final MemoryLayout WEAPON_AREA = MemoryLayout.structLayout(
        MemoryLayout.sequenceLayout(4,JAVA_FLOAT), JAVA_INT);
    public static final int AREA_FRIENDLY_FIRE=1, AREA_NON_HOSTILE_ONLY=2, AREA_UNDERWATER=4,
        AREA_AIR_AND_GROUND=8, AREA_EDGE_DISTANCE=16, AREA_NO_FALLOFF=32, AREA_DELAYED=64,
        AREA_ON_EXPIRY=128, AREA_GROUND_ONLY=256, AREA_INSTANT=512;
    /** 发射时的范围参数、剩余时间、引爆标志、固定爆心坐标与已命中数。 */
    public static final MemoryLayout PROJECTILE_AREA = MemoryLayout.structLayout(
        WEAPON_AREA, JAVA_FLOAT, JAVA_INT, MemoryLayout.sequenceLayout(3,JAVA_FLOAT), JAVA_INT);
    private final Arena arena = Arena.ofConfined();
    private final SymbolLookup library;
    private final MethodHandle damage, repair, turretTurn;

    private MethodHandle bind(String name, FunctionDescriptor descriptor) {
        return Linker.nativeLinker().downcallHandle(library.find(name).orElseThrow(), descriptor);
    }

    static void verifyLayout(SymbolLookup library) throws Throwable {
        String[] names = {"rw_health_state_size", "rw_damage_factors_size", "rw_damage_result_size", "rw_target_state_size", "rw_target_profile_size",
            "rw_turret_motion_size", "rw_turret_state_size", "rw_turret_runtime_size",
            "rw_weapon_state_size", "rw_combat_stats_size", "rw_projectile_state_size",
            "rw_projectile_flight_size", "rw_weapon_ammo_size", "rw_weapon_area_size", "rw_projectile_area_size"};
        MemoryLayout[] layouts = {HEALTH, FACTORS, RESULT, TARGETS, TARGET_PROFILE, TURRET_MOTION, TURRET_STATE,
            TURRET_RUNTIME, WEAPON_STATE, COMBAT_STATS, PROJECTILE_STATE, PROJECTILE_FLIGHT, WEAPON_AMMO,
            WEAPON_AREA, PROJECTILE_AREA};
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
        if (data.byteSize() < layout.byteSize() || !data.isNative() || data.address() % Math.max(4,layout.byteAlignment()) != 0 ||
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
