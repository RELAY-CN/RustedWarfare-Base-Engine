import java.lang.foreign.*;
import java.lang.invoke.MethodHandle;
import java.nio.file.Path;
import static java.lang.foreign.ValueLayout.*;

/** JDK 22+ FFM binding. One instance owns one native world and its library arena. */
public final class RwWorld implements AutoCloseable {
    public static final int MOBILE=1, ORDERABLE=2, CAN_MOVE=4, COLLIDABLE=8,
        AIRBORNE=16, SUBMERGED=32, TRANSPORTED=64, DEAD=128, MOVING=256,
        ATTACHED=512, ACTIVE=1024, REFRESH_POSITION=2048, AUTO_TARGET=4096, BUILDER=8192;
    public static final MemoryLayout CONFIG=MemoryLayout.sequenceLayout(7,JAVA_INT);
    /** 实际余额、预计资金、预计资金计数和 AI 收入难度。 */
    public static final MemoryLayout TEAM_ECONOMY=MemoryLayout.structLayout(JAVA_DOUBLE,JAVA_DOUBLE,JAVA_INT,JAVA_INT);
    /** 资源建筑类型、等级、收入计时。 */
    public static final MemoryLayout INCOME_STATE=MemoryLayout.structLayout(JAVA_INT,JAVA_INT,JAVA_FLOAT);
    /** 目标等级、工厂进度、队首进度。 */
    public static final MemoryLayout UPGRADE_STATE=MemoryLayout.structLayout(JAVA_INT,JAVA_FLOAT,JAVA_FLOAT);
    public static final int INCOME_NONE=0, INCOME_EXTRACTOR=1, INCOME_FABRICATOR=2, INCOME_COMMAND_CENTER=3;
    public static final int INCOME_EXTRACTOR_115=4, INCOME_FABRICATOR_115=5;
    public static final int INCOME_EXTRACTOR_OVERCLOCKED=6, INCOME_EXTRACTOR_REINFORCED=7;
    public static final MemoryLayout UNIT=MemoryLayout.sequenceLayout(38,JAVA_INT);
    public static final MemoryLayout COLLISION=MemoryLayout.sequenceLayout(25,JAVA_INT);
    public static final int MOVE_NONE=0, MOVE_LAND=1, MOVE_BUILDING=2, MOVE_AIR=3, MOVE_WATER=4,
        MOVE_HOVER=5, MOVE_OVER_CLIFF=6, MOVE_OVER_CLIFF_WATER=7;
    public static final int PATH_LOCKSTEP=1, UNIT_PATH_CAPACITY=120;
    public static final int COMMAND_APPEND=1, COMMAND_MERGE_TAIL=2, COMMAND_LOOSE=4;
    public static final MemoryLayout TILE_COST=MemoryLayout.sequenceLayout(4,JAVA_BYTE);
    /** 地表、物件、覆盖三层，各包含一个标志字节和一个有符号代价字节。 */
    public static final MemoryLayout MAP_TILE=MemoryLayout.sequenceLayout(6,JAVA_BYTE);
    public static final byte TILE_PRESENT=1, TILE_RESOURCE=64;
    /** 依次为移动类型、忽略地形时间、受阻时间和连续畅通步数。 */
    public static final MemoryLayout TERRAIN_STATE=MemoryLayout.structLayout(JAVA_INT,JAVA_FLOAT,JAVA_FLOAT,JAVA_INT);
    public static final MemoryLayout FOOTPRINT=MemoryLayout.structLayout(JAVA_INT,JAVA_FLOAT,JAVA_FLOAT,
        MemoryLayout.sequenceLayout(8,JAVA_SHORT));
    public static final MemoryLayout VEC2=MemoryLayout.structLayout(JAVA_FLOAT,JAVA_FLOAT);
    /** 队列长度、工厂进度、队首进度、集结点开关与坐标。 */
    public static final MemoryLayout FACTORY_STATE=MemoryLayout.structLayout(JAVA_INT,JAVA_FLOAT,JAVA_FLOAT,JAVA_INT,VEC2);
    /** 队伍单位上限、已使用名额和排队中单位数。 */
    public static final MemoryLayout TEAM_POPULATION=MemoryLayout.sequenceLayout(3,JAVA_INT);
    /** 预热、工作姿态、持续工作位与上次施工的欠费结果。 */
    public static final MemoryLayout BUILDER_STATE=MemoryLayout.structLayout(JAVA_FLOAT,JAVA_INT,JAVA_INT,JAVA_INT);
    /** 同队资源短缺缓存的清理计时和欠费标志。 */
    public static final MemoryLayout TEAM_BUILD_STATE=MemoryLayout.structLayout(JAVA_FLOAT,JAVA_INT);
    public static final MemoryLayout PATH_OPTIONS=MemoryLayout.sequenceLayout(5,JAVA_INT);
    public static final MemoryLayout PATH_STATE=MemoryLayout.structLayout(VEC2,JAVA_INT,JAVA_INT,JAVA_INT,JAVA_INT);
    public static final MemoryLayout ROUTE_DRIVER=MemoryLayout.structLayout(JAVA_FLOAT,JAVA_FLOAT,JAVA_INT);
    public static final MemoryLayout MOVE_ORDER=MemoryLayout.structLayout(VEC2,JAVA_INT);
    public static final MemoryLayout MOVE_STATUS=MemoryLayout.structLayout(VEC2,JAVA_INT,JAVA_FLOAT,JAVA_FLOAT,JAVA_FLOAT);
    public static final MemoryLayout FORMATION=MemoryLayout.structLayout(JAVA_INT,JAVA_INT,JAVA_INT,JAVA_INT,JAVA_INT,VEC2,JAVA_FLOAT,JAVA_FLOAT,JAVA_FLOAT,JAVA_FLOAT,JAVA_FLOAT);
    public static final int KEEP_WRECK=1, CLEAR_COLLIDABLE=2, DEATH_BUILDING=4;
    public static final int CLEAR_CARGO=8, KILL_CARGO=16, DEFER_CARGO=32;
    public static final int IGNORE_HEALTH=64;
    public static final MemoryLayout LIFECYCLE=MemoryLayout.structLayout(JAVA_LONG,JAVA_INT,JAVA_INT,JAVA_INT,JAVA_INT);
    public static final MemoryLayout OBJECT=MemoryLayout.structLayout(UNIT,COLLISION,RwCombat.HEALTH,
        LIFECYCLE,FORMATION,MOVE_STATUS,PATH_STATE);
    public static final MemoryLayout TEAM_UNIT_COUNTS=MemoryLayout.sequenceLayout(3,JAVA_INT);
    public static final MemoryLayout ATTACHMENT=MemoryLayout.sequenceLayout(7,JAVA_INT);
    public static final MemoryLayout ATTACHMENT_SLOT=MemoryLayout.sequenceLayout(2,JAVA_INT);
    public static final MemoryLayout ATTACHMENT_TRANSFORM=MemoryLayout.sequenceLayout(8,JAVA_INT);
    public static final MemoryLayout DEATH_FALL=MemoryLayout.structLayout(
        JAVA_FLOAT,JAVA_FLOAT,JAVA_FLOAT,JAVA_INT,JAVA_INT,JAVA_INT);
    public static final int ONLY_PARENT_TARGET=1, INHERIT_TARGET_IF_EMPTY=2;
    public static final int DESTROYED=1, ATTACHMENT_REMOVED=2, NEW_MESSAGE=3, ADD_ENERGY=1;
    public static final int TRANSPORT_UNLOADED_OR_REMOVED=4, LEFT_TRANSPORT=5;
    public static final int TRANSPORTING_NEW_UNIT=6, ENTERED_TRANSPORT=7, TEAM_CHANGED=8, KILLED_UNIT=9;
    public static final int TRANSPORT_COUNT_UNITS=1, TRANSPORT_UNLOADING=2, TRANSPORT_ALLOW_NEUTRAL=4,
        TRANSPORT_BLOCK_AIR_WATER=8, TRANSPORT_BLOCK_CARRIERS=16, TRANSPORT_CANNOT_BE_LOADED=32,
        TRANSPORT_ADOPT_TEAM=64, TRANSPORT_NEUTRAL_WHEN_EMPTY=128, TRANSPORT_KEEP_CARGO_TEAM=256;
    /** 依次为容量、自身占格、标志、移动掩码、自身标签数、接收标签数。 */
    public static final MemoryLayout TRANSPORT_RULES=MemoryLayout.sequenceLayout(6,JAVA_INT);
    /** 横、纵偏移、角度、高度增量、保留高度、驶离距离、保留订单。 */
    public static final MemoryLayout UNLOAD_RULES=MemoryLayout.structLayout(
        JAVA_FLOAT,JAVA_FLOAT,JAVA_FLOAT,JAVA_FLOAT,JAVA_INT,JAVA_FLOAT,JAVA_INT);
    /** 待避碰的载具 ID 和剩余时间。 */
    public static final MemoryLayout UNLOAD_STATE=MemoryLayout.structLayout(JAVA_INT,JAVA_FLOAT);
    public static final int MESSAGE_NONE=0, MESSAGE_SELF=1, MESSAGE_EVENT_SOURCE=2;
    public static final MemoryLayout EVENT_STATE=MemoryLayout.structLayout(JAVA_INT,JAVA_FLOAT,JAVA_INT);
    public static final MemoryLayout EVENT_LISTENER=MemoryLayout.structLayout(
        JAVA_INT,JAVA_INT,JAVA_INT,JAVA_INT,JAVA_FLOAT);
    public static final MemoryLayout QUEUED_EVENT=MemoryLayout.structLayout(
        JAVA_INT,JAVA_INT,JAVA_INT,JAVA_INT,EVENT_LISTENER);
    public static final long OBJECT_HEALTH=UNIT.byteSize()+COLLISION.byteSize(),
        OBJECT_LIFECYCLE=OBJECT_HEALTH+RwCombat.HEALTH.byteSize();
    // ABI 字偏移，绑定只描述布局，不参与模拟计算。
    public static final int X=0,Y=1,PUSH_X=4,PUSH_Y=5,HEADING=6,THROTTLE=9,SPEED=10,
        ACCELERATION=11,DECELERATION=12,Y_SCALE=13,TURN_SPEED=14,RADIUS=21,MASS=22,ID=25,TEAM=26,LEADER_ID=28,LAST_CONTACT=32,FLAGS=34,NEXT_QUERY_MS=36;
    public static final int FORMATION_SIZE=3;
    private final Arena arena=Arena.ofConfined();
    private final SymbolLookup library;
    private final MethodHandle add,set,get,remove,step,collide,count,idAt,clock,stateHashVersion,stateHash,destroy;
    private final MethodHandle setTeamEconomy,getTeamEconomy,setIncomeMultiplier,getIncomeMultiplier;
    private final MethodHandle setIncome,getIncome,addCredits,trySpendCredits;
    private final MethodHandle tryUpgrade,getUpgrade,tryConvertExtractor,getQueuedExtractorKind;
    private final MethodHandle setTeamUnitLimit,getTeamPopulation,tryProduceBuilder,setRally,getFactory,getProducerId;
    private final MethodHandle commandRepair,getQueuedRepairTarget,getBuilder,setBuildCost,getBuildCost,getTeamBuildState;
    private final MethodHandle commandReclaim,getQueuedReclaimTarget;
    private final MethodHandle commandBuild,getQueuedBuildKind,getBuildFailureMs,setMapTiles;
    private final MethodHandle setCostLayer,queueUnitPath,planUnitPath,getUnitPath,setRouteDriver;
    private final MethodHandle setFootprint,rebuildBuildings,getCostLayer;
    private final MethodHandle setTerrainState,getTerrainState;
    private final MethodHandle queueMove,clearMoves,getMove,formMoves,getFormation,commandMove,getQueuedMove;
    private final MethodHandle setHealth,getHealth,healthDamage,healthRepair;
    private final MethodHandle setTargets,getTargets,setTargetProfile,getTargetProfile,setTurrets,getTurrets;
    private final MethodHandle setTurretRuntime,getTurretRuntime;
    private final MethodHandle setWeapons,getWeapons,setRandomSeed,getRandomSeed,setCombatStats,getCombatStats;
    private final MethodHandle projectileCount,projectileAt,projectileGroundAt,projectileFlightAt,setAmmo,getAmmo;
    private final MethodHandle setWeaponArea,getWeaponArea,projectileAreaAt;
    private final MethodHandle enableLifecycle,getObject,objectCount,objectIdAt,teamUnitCounts,kill,checkDeath,damage,removeWreck,removeObject;
    private final MethodHandle configureAttachments,attach,detach,getAttachments;
    private final MethodHandle setAttachmentTransforms,updateAttachments,setHeight,getHeight;
    private final MethodHandle setAttachmentTargets,setTargetTimer,getTargetTimer,setAttackTimer,getAttackTimer;
    private final MethodHandle setTransportParent,getTransportParent;
    private final MethodHandle setDeathFall,getDeathFall;
    private final MethodHandle setCargo,getCargo,clearCargo,setCargoCondition,setAttachmentCargo,setAttachmentKeepTeam;
    private final MethodHandle loadCargoUnchecked,removeCargo;
    private final MethodHandle setUnloadRules,getUnloadState,unloadCargo,unloadLastCargo,setAttachmentUnloadPosition;
    private final MethodHandle setTransportRules,cargoSlotsUsed,canLoadCargo,tryLoadCargo;
    private final MethodHandle setAttachmentBuild, attachCreated, setBuildProgress, setPaidBuildProgress, getPaidBuildProgress;
    private final MethodHandle setEvents,getEvents,eventCount,eventAt,emitEvent,processEvents;
    private MemorySegment world=MemorySegment.NULL;
    // 生命周期调用可能同步 upcall；C 拒绝销毁时，Java 也必须保留句柄和 library arena。
    private int lifecycleCalls;

    private MethodHandle bind(String name,FunctionDescriptor descriptor) {
        return Linker.nativeLinker().downcallHandle(library.find(name).orElseThrow(),descriptor);
    }
    public static void check(int status) {
        if (status!=0) throw new IllegalStateException("World status " + status);
    }
    public static void putFloat(MemorySegment unit,int word,float value) { unit.set(JAVA_FLOAT,word*4L,value); }
    public static void putInt(MemorySegment unit,int word,int value) { unit.set(JAVA_INT,word*4L,value); }
    public static int word(MemorySegment unit,int offset) { return unit.get(JAVA_INT,offset*4L); }
    private static MemorySegment sized(MemorySegment data,long bytes) {
        if (data.byteSize()<bytes) throw new IllegalArgumentException("Buffer requires " + bytes + " bytes");
        return data;
    }

    public RwWorld(Path path,MemorySegment config) throws Throwable {
        try {
            sized(config,CONFIG.byteSize());
            library=SymbolLookup.libraryLookup(path.toAbsolutePath(),arena);
            RwCombat.verifyLayout(library);
            if ((int)bind("rw_unit_state_size",FunctionDescriptor.of(JAVA_INT)).invokeExact()!=UNIT.byteSize() ||
                (int)bind("rw_team_economy_size",FunctionDescriptor.of(JAVA_INT)).invokeExact()!=TEAM_ECONOMY.byteSize() ||
                (int)bind("rw_income_state_size",FunctionDescriptor.of(JAVA_INT)).invokeExact()!=INCOME_STATE.byteSize() ||
                (int)bind("rw_upgrade_state_size",FunctionDescriptor.of(JAVA_INT)).invokeExact()!=UPGRADE_STATE.byteSize() ||
                (int)bind("rw_factory_state_size",FunctionDescriptor.of(JAVA_INT)).invokeExact()!=FACTORY_STATE.byteSize() ||
                (int)bind("rw_team_population_size",FunctionDescriptor.of(JAVA_INT)).invokeExact()!=TEAM_POPULATION.byteSize() ||
                (int)bind("rw_builder_state_size",FunctionDescriptor.of(JAVA_INT)).invokeExact()!=BUILDER_STATE.byteSize() ||
                (int)bind("rw_team_build_state_size",FunctionDescriptor.of(JAVA_INT)).invokeExact()!=TEAM_BUILD_STATE.byteSize() ||
                (int)bind("rw_collision_state_size",FunctionDescriptor.of(JAVA_INT)).invokeExact()!=COLLISION.byteSize())
                throw new IllegalStateException("Incompatible world ABI");
            add=bind("rw_world_add",FunctionDescriptor.of(JAVA_INT,ADDRESS,ADDRESS));
            set=bind("rw_world_set",FunctionDescriptor.of(JAVA_INT,ADDRESS,ADDRESS));
            get=bind("rw_world_get",FunctionDescriptor.of(JAVA_INT,ADDRESS,JAVA_INT,ADDRESS,ADDRESS));
            remove=bind("rw_world_remove",FunctionDescriptor.of(JAVA_INT,ADDRESS,JAVA_INT));
            step=bind("rw_world_step",FunctionDescriptor.of(JAVA_INT,ADDRESS,JAVA_FLOAT));
            collide=bind("rw_world_collide",FunctionDescriptor.of(JAVA_INT,ADDRESS,JAVA_FLOAT,JAVA_INT,JAVA_INT));
            count=bind("rw_world_count",FunctionDescriptor.of(JAVA_INT,ADDRESS));
            idAt=bind("rw_world_id_at",FunctionDescriptor.of(JAVA_INT,ADDRESS,JAVA_INT,ADDRESS));
            clock=bind("rw_world_clock",FunctionDescriptor.of(JAVA_INT,ADDRESS,ADDRESS,ADDRESS));
            setTeamEconomy=bind("rw_world_set_team_economy",FunctionDescriptor.of(JAVA_INT,ADDRESS,JAVA_INT,ADDRESS));
            getTeamEconomy=bind("rw_world_get_team_economy",FunctionDescriptor.of(JAVA_INT,ADDRESS,JAVA_INT,ADDRESS));
            setIncomeMultiplier=bind("rw_world_set_income_multiplier",FunctionDescriptor.of(JAVA_INT,ADDRESS,JAVA_FLOAT));
            getIncomeMultiplier=bind("rw_world_get_income_multiplier",FunctionDescriptor.of(JAVA_INT,ADDRESS,ADDRESS));
            setIncome=bind("rw_world_set_income",FunctionDescriptor.of(JAVA_INT,ADDRESS,JAVA_INT,ADDRESS));
            getIncome=bind("rw_world_get_income",FunctionDescriptor.of(JAVA_INT,ADDRESS,JAVA_INT,ADDRESS));
            tryUpgrade=bind("rw_world_try_upgrade",FunctionDescriptor.of(
                JAVA_INT,ADDRESS,JAVA_INT,JAVA_INT,JAVA_INT,ADDRESS));
            getUpgrade=bind("rw_world_get_upgrade",FunctionDescriptor.of(JAVA_INT,ADDRESS,JAVA_INT,ADDRESS));
            tryConvertExtractor=bind("rw_world_try_convert_extractor",FunctionDescriptor.of(
                JAVA_INT,ADDRESS,JAVA_INT,JAVA_INT,JAVA_INT,ADDRESS));
            getQueuedExtractorKind=bind("rw_world_get_queued_extractor_kind",FunctionDescriptor.of(
                JAVA_INT,ADDRESS,JAVA_INT,JAVA_INT,ADDRESS));
            setTeamUnitLimit=bind("rw_world_set_team_unit_limit",FunctionDescriptor.of(JAVA_INT,ADDRESS,JAVA_INT,JAVA_INT));
            getTeamPopulation=bind("rw_world_get_team_population",FunctionDescriptor.of(JAVA_INT,ADDRESS,JAVA_INT,ADDRESS));
            tryProduceBuilder=bind("rw_world_try_produce_builder",FunctionDescriptor.of(
                JAVA_INT,ADDRESS,JAVA_INT,JAVA_INT,ADDRESS));
            setRally=bind("rw_world_set_rally",FunctionDescriptor.of(JAVA_INT,ADDRESS,JAVA_INT,ADDRESS));
            getFactory=bind("rw_world_get_factory",FunctionDescriptor.of(JAVA_INT,ADDRESS,JAVA_INT,ADDRESS));
            getProducerId=bind("rw_world_get_producer_id",FunctionDescriptor.of(JAVA_INT,ADDRESS,JAVA_INT,ADDRESS));
            commandRepair=bind("rw_world_command_repair",FunctionDescriptor.of(JAVA_INT,ADDRESS,JAVA_INT,JAVA_INT,JAVA_INT));
            getQueuedRepairTarget=bind("rw_world_get_queued_repair_target",FunctionDescriptor.of(
                JAVA_INT,ADDRESS,JAVA_INT,JAVA_INT,ADDRESS));
            commandReclaim=bind("rw_world_command_reclaim",FunctionDescriptor.of(JAVA_INT,ADDRESS,JAVA_INT,JAVA_INT,JAVA_INT));
            getQueuedReclaimTarget=bind("rw_world_get_queued_reclaim_target",FunctionDescriptor.of(
                JAVA_INT,ADDRESS,JAVA_INT,JAVA_INT,ADDRESS));
            getBuilder=bind("rw_world_get_builder",FunctionDescriptor.of(JAVA_INT,ADDRESS,JAVA_INT,ADDRESS));
            setBuildCost=bind("rw_world_set_build_cost",FunctionDescriptor.of(JAVA_INT,ADDRESS,JAVA_INT,JAVA_INT));
            getBuildCost=bind("rw_world_get_build_cost",FunctionDescriptor.of(JAVA_INT,ADDRESS,JAVA_INT,ADDRESS));
            getTeamBuildState=bind("rw_world_get_team_build_state",FunctionDescriptor.of(JAVA_INT,ADDRESS,JAVA_INT,ADDRESS));
            commandBuild=bind("rw_world_command_build",FunctionDescriptor.of(JAVA_INT,ADDRESS,JAVA_INT,JAVA_INT,ADDRESS,JAVA_INT));
            getQueuedBuildKind=bind("rw_world_get_queued_build_kind",FunctionDescriptor.of(JAVA_INT,ADDRESS,JAVA_INT,JAVA_INT,ADDRESS));
            getBuildFailureMs=bind("rw_world_get_build_failure_ms",FunctionDescriptor.of(JAVA_INT,ADDRESS,JAVA_INT,ADDRESS));
            setMapTiles=bind("rw_world_set_map_tiles",FunctionDescriptor.of(JAVA_INT,ADDRESS,ADDRESS,JAVA_INT));
            addCredits=bind("rw_world_add_credits",FunctionDescriptor.of(JAVA_INT,ADDRESS,JAVA_INT,JAVA_FLOAT));
            trySpendCredits=bind("rw_world_try_spend_credits",FunctionDescriptor.of(JAVA_INT,ADDRESS,JAVA_INT,JAVA_DOUBLE,ADDRESS));
            stateHashVersion=bind("rw_world_state_hash_version",FunctionDescriptor.of(JAVA_INT));
            stateHash=bind("rw_world_state_hash",FunctionDescriptor.of(JAVA_INT,ADDRESS,ADDRESS,ADDRESS));
            destroy=bind("rw_world_destroy",FunctionDescriptor.ofVoid(ADDRESS));
            setCostLayer=bind("rw_world_set_cost_layer",FunctionDescriptor.of(JAVA_INT,ADDRESS,JAVA_INT,ADDRESS,JAVA_INT));
            getCostLayer=bind("rw_world_get_cost_layer",FunctionDescriptor.of(JAVA_INT,ADDRESS,JAVA_INT,ADDRESS,JAVA_INT));
            setTerrainState=bind("rw_world_set_terrain_state",FunctionDescriptor.of(JAVA_INT,ADDRESS,JAVA_INT,ADDRESS));
            getTerrainState=bind("rw_world_get_terrain_state",FunctionDescriptor.of(JAVA_INT,ADDRESS,JAVA_INT,ADDRESS));
            setFootprint=bind("rw_world_set_footprint",FunctionDescriptor.of(JAVA_INT,ADDRESS,JAVA_INT,ADDRESS));
            rebuildBuildings=bind("rw_world_rebuild_buildings",FunctionDescriptor.of(JAVA_INT,ADDRESS));
            queueUnitPath=bind("rw_world_queue_unit_path",FunctionDescriptor.of(JAVA_INT,ADDRESS,JAVA_INT,VEC2,ADDRESS));
            planUnitPath=bind("rw_world_plan_unit_path",FunctionDescriptor.of(JAVA_INT,ADDRESS,JAVA_INT,VEC2,ADDRESS));
            getUnitPath=bind("rw_world_get_unit_path",FunctionDescriptor.of(JAVA_INT,ADDRESS,JAVA_INT,ADDRESS,ADDRESS,JAVA_INT));
            setRouteDriver=bind("rw_world_set_route_driver",FunctionDescriptor.of(JAVA_INT,ADDRESS,JAVA_INT,ADDRESS));
            queueMove=bind("rw_world_queue_move",FunctionDescriptor.of(JAVA_INT,ADDRESS,JAVA_INT,ADDRESS));
            commandMove=bind("rw_world_command_move",FunctionDescriptor.of(JAVA_INT,ADDRESS,ADDRESS,JAVA_INT,ADDRESS,JAVA_INT));
            getQueuedMove=bind("rw_world_get_queued_move",FunctionDescriptor.of(JAVA_INT,ADDRESS,JAVA_INT,JAVA_INT,ADDRESS));
            clearMoves=bind("rw_world_clear_moves",FunctionDescriptor.of(JAVA_INT,ADDRESS,JAVA_INT));
            getMove=bind("rw_world_get_move",FunctionDescriptor.of(JAVA_INT,ADDRESS,JAVA_INT,ADDRESS));
            formMoves=bind("rw_world_form_moves",FunctionDescriptor.of(JAVA_INT,ADDRESS,ADDRESS,JAVA_INT,JAVA_INT));
            getFormation=bind("rw_world_get_formation",FunctionDescriptor.of(JAVA_INT,ADDRESS,JAVA_INT,ADDRESS));
            setHealth=bind("rw_world_set_health",FunctionDescriptor.of(JAVA_INT,ADDRESS,JAVA_INT,ADDRESS));
            getHealth=bind("rw_world_get_health",FunctionDescriptor.of(JAVA_INT,ADDRESS,JAVA_INT,ADDRESS));
            healthDamage=bind("rw_world_health_damage",FunctionDescriptor.of(JAVA_INT,ADDRESS,JAVA_INT,JAVA_FLOAT,ADDRESS,JAVA_INT,ADDRESS));
            healthRepair=bind("rw_world_health_repair",FunctionDescriptor.of(JAVA_INT,ADDRESS,JAVA_INT,JAVA_FLOAT,ADDRESS));
            setTargets=bind("rw_world_set_targets",FunctionDescriptor.of(JAVA_INT,ADDRESS,JAVA_INT,ADDRESS,ADDRESS));
            getTargets=bind("rw_world_get_targets",FunctionDescriptor.of(JAVA_INT,ADDRESS,JAVA_INT,ADDRESS,ADDRESS,JAVA_INT));
            setTargetProfile=bind("rw_world_set_target_profile",FunctionDescriptor.of(JAVA_INT,ADDRESS,JAVA_INT,ADDRESS));
            getTargetProfile=bind("rw_world_get_target_profile",FunctionDescriptor.of(JAVA_INT,ADDRESS,JAVA_INT,ADDRESS));
            setTurrets=bind("rw_world_set_turrets",FunctionDescriptor.of(JAVA_INT,ADDRESS,JAVA_INT,ADDRESS,JAVA_INT));
            getTurrets=bind("rw_world_get_turrets",FunctionDescriptor.of(JAVA_INT,ADDRESS,JAVA_INT,ADDRESS,JAVA_INT,ADDRESS));
            setTurretRuntime=bind("rw_world_set_turret_runtime",FunctionDescriptor.of(JAVA_INT,ADDRESS,JAVA_INT,ADDRESS,JAVA_INT));
            getTurretRuntime=bind("rw_world_get_turret_runtime",FunctionDescriptor.of(JAVA_INT,ADDRESS,JAVA_INT,ADDRESS,JAVA_INT,ADDRESS));
            setWeapons=bind("rw_world_set_weapons",FunctionDescriptor.of(JAVA_INT,ADDRESS,JAVA_INT,ADDRESS,JAVA_INT));
            getWeapons=bind("rw_world_get_weapons",FunctionDescriptor.of(JAVA_INT,ADDRESS,JAVA_INT,ADDRESS,JAVA_INT,ADDRESS));
            setRandomSeed=bind("rw_world_set_random_seed",FunctionDescriptor.of(JAVA_INT,ADDRESS,JAVA_INT));
            getRandomSeed=bind("rw_world_get_random_seed",FunctionDescriptor.of(JAVA_INT,ADDRESS,ADDRESS));
            setCombatStats=bind("rw_world_set_combat_stats",FunctionDescriptor.of(JAVA_INT,ADDRESS,JAVA_INT,ADDRESS));
            getCombatStats=bind("rw_world_get_combat_stats",FunctionDescriptor.of(JAVA_INT,ADDRESS,JAVA_INT,ADDRESS));
            projectileCount=bind("rw_world_projectile_count",FunctionDescriptor.of(JAVA_INT,ADDRESS));
            projectileAt=bind("rw_world_projectile_at",FunctionDescriptor.of(JAVA_INT,ADDRESS,JAVA_INT,ADDRESS));
            projectileGroundAt=bind("rw_world_projectile_ground_at",FunctionDescriptor.of(JAVA_INT,ADDRESS,JAVA_INT,ADDRESS));
            projectileFlightAt=bind("rw_world_projectile_flight_at",FunctionDescriptor.of(JAVA_INT,ADDRESS,JAVA_INT,ADDRESS));
            setAmmo=bind("rw_world_set_ammo",FunctionDescriptor.of(JAVA_INT,ADDRESS,JAVA_INT,ADDRESS,JAVA_INT));
            getAmmo=bind("rw_world_get_ammo",FunctionDescriptor.of(JAVA_INT,ADDRESS,JAVA_INT,ADDRESS,JAVA_INT,ADDRESS));
            setWeaponArea=bind("rw_world_set_weapon_area",FunctionDescriptor.of(JAVA_INT,ADDRESS,JAVA_INT,ADDRESS,JAVA_INT));
            getWeaponArea=bind("rw_world_get_weapon_area",FunctionDescriptor.of(JAVA_INT,ADDRESS,JAVA_INT,ADDRESS,JAVA_INT,ADDRESS));
            projectileAreaAt=bind("rw_world_projectile_area_at",FunctionDescriptor.of(JAVA_INT,ADDRESS,JAVA_INT,ADDRESS,ADDRESS,JAVA_INT));
            if ((int)bind("rw_lifecycle_state_size",FunctionDescriptor.of(JAVA_INT)).invokeExact()!=LIFECYCLE.byteSize() ||
                (int)bind("rw_object_state_size",FunctionDescriptor.of(JAVA_INT)).invokeExact()!=OBJECT.byteSize() ||
                (int)bind("rw_attachment_state_size",FunctionDescriptor.of(JAVA_INT)).invokeExact()!=ATTACHMENT.byteSize() ||
                (int)bind("rw_attachment_transform_size",FunctionDescriptor.of(JAVA_INT)).invokeExact()!=ATTACHMENT_TRANSFORM.byteSize() ||
                (int)bind("rw_death_fall_state_size",FunctionDescriptor.of(JAVA_INT)).invokeExact()!=DEATH_FALL.byteSize() ||
                (int)bind("rw_transport_rules_size",FunctionDescriptor.of(JAVA_INT)).invokeExact()!=TRANSPORT_RULES.byteSize() ||
                (int)bind("rw_unload_rules_size",FunctionDescriptor.of(JAVA_INT)).invokeExact()!=UNLOAD_RULES.byteSize() ||
                (int)bind("rw_unload_state_size",FunctionDescriptor.of(JAVA_INT)).invokeExact()!=UNLOAD_STATE.byteSize() ||
                (int)bind("rw_event_state_size",FunctionDescriptor.of(JAVA_INT)).invokeExact()!=EVENT_STATE.byteSize() ||
                (int)bind("rw_event_listener_size",FunctionDescriptor.of(JAVA_INT)).invokeExact()!=EVENT_LISTENER.byteSize() ||
                (int)bind("rw_queued_event_size",FunctionDescriptor.of(JAVA_INT)).invokeExact()!=QUEUED_EVENT.byteSize())
                throw new IllegalStateException("Incompatible lifecycle ABI");
            enableLifecycle=bind("rw_world_enable_lifecycle",FunctionDescriptor.of(JAVA_INT,ADDRESS,JAVA_INT,JAVA_INT,JAVA_INT));
            getObject=bind("rw_world_get_object",FunctionDescriptor.of(JAVA_INT,ADDRESS,JAVA_INT,ADDRESS));
            objectCount=bind("rw_world_object_count",FunctionDescriptor.of(JAVA_INT,ADDRESS));
            objectIdAt=bind("rw_world_object_id_at",FunctionDescriptor.of(JAVA_INT,ADDRESS,JAVA_INT,ADDRESS));
            teamUnitCounts=bind("rw_world_team_unit_counts",FunctionDescriptor.of(JAVA_INT,ADDRESS,JAVA_INT,ADDRESS));
            kill=bind("rw_world_kill",FunctionDescriptor.of(JAVA_INT,ADDRESS,JAVA_INT));
            checkDeath=bind("rw_world_check_death",FunctionDescriptor.of(JAVA_INT,ADDRESS,JAVA_INT));
            damage=bind("rw_world_damage",FunctionDescriptor.of(JAVA_INT,ADDRESS,JAVA_INT,JAVA_FLOAT,ADDRESS,JAVA_INT,ADDRESS));
            removeWreck=bind("rw_world_remove_wreck",FunctionDescriptor.of(JAVA_INT,ADDRESS,JAVA_INT));
            removeObject=bind("rw_world_remove_object",FunctionDescriptor.of(JAVA_INT,ADDRESS,JAVA_INT));
            configureAttachments=bind("rw_world_configure_attachments",FunctionDescriptor.of(JAVA_INT,ADDRESS,JAVA_INT,ADDRESS,JAVA_INT,JAVA_INT));
            attach=bind("rw_world_attach",FunctionDescriptor.of(JAVA_INT,ADDRESS,JAVA_INT,JAVA_INT,JAVA_INT));
            detach=bind("rw_world_detach",FunctionDescriptor.of(JAVA_INT,ADDRESS,JAVA_INT));
            getAttachments=bind("rw_world_get_attachments",FunctionDescriptor.of(JAVA_INT,ADDRESS,JAVA_INT,ADDRESS,ADDRESS,JAVA_INT));
            setAttachmentTransforms=bind("rw_world_set_attachment_transforms",FunctionDescriptor.of(JAVA_INT,ADDRESS,JAVA_INT,ADDRESS,JAVA_INT));
            updateAttachments=bind("rw_world_update_attachments",FunctionDescriptor.of(JAVA_INT,ADDRESS,JAVA_INT));
            setHeight=bind("rw_world_set_height",FunctionDescriptor.of(JAVA_INT,ADDRESS,JAVA_INT,JAVA_FLOAT));
            getHeight=bind("rw_world_get_height",FunctionDescriptor.of(JAVA_INT,ADDRESS,JAVA_INT,ADDRESS));
            setDeathFall=bind("rw_world_set_death_fall",FunctionDescriptor.of(JAVA_INT,ADDRESS,JAVA_INT,ADDRESS));
            getDeathFall=bind("rw_world_get_death_fall",FunctionDescriptor.of(JAVA_INT,ADDRESS,JAVA_INT,ADDRESS));
            setAttachmentTargets=bind("rw_world_set_attachment_targets",FunctionDescriptor.of(JAVA_INT,ADDRESS,JAVA_INT,ADDRESS,JAVA_INT));
            setTargetTimer=bind("rw_world_set_target_timer",FunctionDescriptor.of(JAVA_INT,ADDRESS,JAVA_INT,JAVA_FLOAT));
            getTargetTimer=bind("rw_world_get_target_timer",FunctionDescriptor.of(JAVA_INT,ADDRESS,JAVA_INT,ADDRESS));
            setAttackTimer=bind("rw_world_set_attack_timer",FunctionDescriptor.of(JAVA_INT,ADDRESS,JAVA_INT,JAVA_FLOAT));
            getAttackTimer=bind("rw_world_get_attack_timer",FunctionDescriptor.of(JAVA_INT,ADDRESS,JAVA_INT,ADDRESS));
            setTransportParent=bind("rw_world_set_transport_parent",FunctionDescriptor.of(JAVA_INT,ADDRESS,JAVA_INT,JAVA_INT));
            getTransportParent=bind("rw_world_get_transport_parent",FunctionDescriptor.of(JAVA_INT,ADDRESS,JAVA_INT,ADDRESS));
            setCargo=bind("rw_world_set_cargo",FunctionDescriptor.of(JAVA_INT,ADDRESS,JAVA_INT,ADDRESS,JAVA_INT));
            getCargo=bind("rw_world_get_cargo",FunctionDescriptor.of(JAVA_INT,ADDRESS,JAVA_INT,ADDRESS,ADDRESS,JAVA_INT));
            clearCargo=bind("rw_world_clear_cargo",FunctionDescriptor.of(JAVA_INT,ADDRESS,JAVA_INT,JAVA_INT));
            setTransportRules=bind("rw_world_set_transport_rules",FunctionDescriptor.of(JAVA_INT,ADDRESS,JAVA_INT,ADDRESS,ADDRESS));
            cargoSlotsUsed=bind("rw_world_cargo_slots_used",FunctionDescriptor.of(JAVA_INT,ADDRESS,JAVA_INT,ADDRESS));
            var cargoCheck=FunctionDescriptor.of(JAVA_INT,ADDRESS,JAVA_INT,JAVA_INT,JAVA_INT,ADDRESS);
            canLoadCargo=bind("rw_world_can_load_cargo",cargoCheck);
            tryLoadCargo=bind("rw_world_try_load_cargo",cargoCheck);
            loadCargoUnchecked=bind("rw_world_load_cargo_unchecked",FunctionDescriptor.of(JAVA_INT,ADDRESS,JAVA_INT,JAVA_INT));
            removeCargo=bind("rw_world_remove_cargo",FunctionDescriptor.of(JAVA_INT,ADDRESS,JAVA_INT,JAVA_INT));
            setUnloadRules=bind("rw_world_set_unload_rules",FunctionDescriptor.of(JAVA_INT,ADDRESS,JAVA_INT,ADDRESS));
            getUnloadState=bind("rw_world_get_unload_state",FunctionDescriptor.of(JAVA_INT,ADDRESS,JAVA_INT,ADDRESS));
            unloadCargo=bind("rw_world_unload_cargo",FunctionDescriptor.of(JAVA_INT,ADDRESS,JAVA_INT,JAVA_INT,JAVA_INT,JAVA_INT,ADDRESS));
            unloadLastCargo=bind("rw_world_unload_last_cargo",FunctionDescriptor.of(JAVA_INT,ADDRESS,JAVA_INT,JAVA_INT,ADDRESS));
            setCargoCondition=bind("rw_world_set_cargo_condition",FunctionDescriptor.of(JAVA_INT,ADDRESS,JAVA_INT,ADDRESS,ADDRESS));
            setAttachmentCargo=bind("rw_world_set_attachment_cargo",FunctionDescriptor.of(JAVA_INT,ADDRESS,JAVA_INT,ADDRESS,JAVA_INT));
            var slots = FunctionDescriptor.of(JAVA_INT, ADDRESS, JAVA_INT, ADDRESS, JAVA_INT);
            setAttachmentBuild = bind("rw_world_set_attachment_build", slots);
            setAttachmentKeepTeam = bind("rw_world_set_attachment_keep_team", slots);
            setAttachmentUnloadPosition = bind("rw_world_set_attachment_unload_position", slots);
            attachCreated = bind("rw_world_attach_created", slots);
            var progress = FunctionDescriptor.of(JAVA_INT, ADDRESS, JAVA_INT, JAVA_FLOAT);
            setBuildProgress = bind("rw_world_set_build_progress", progress);
            setPaidBuildProgress = bind("rw_world_set_paid_build_progress", progress);
            getPaidBuildProgress = bind("rw_world_get_paid_build_progress",
                FunctionDescriptor.of(JAVA_INT, ADDRESS, JAVA_INT, ADDRESS));
            setEvents=bind("rw_world_set_events",FunctionDescriptor.of(JAVA_INT,ADDRESS,JAVA_INT,ADDRESS,ADDRESS));
            getEvents=bind("rw_world_get_events",FunctionDescriptor.of(JAVA_INT,ADDRESS,JAVA_INT,ADDRESS,ADDRESS,JAVA_INT));
            eventCount=bind("rw_world_event_count",FunctionDescriptor.of(JAVA_INT,ADDRESS));
            eventAt=bind("rw_world_event_at",FunctionDescriptor.of(JAVA_INT,ADDRESS,JAVA_INT,ADDRESS));
            emitEvent=bind("rw_world_emit_event",FunctionDescriptor.of(JAVA_INT,ADDRESS,JAVA_INT,JAVA_INT,JAVA_INT));
            processEvents=bind("rw_world_process_events",FunctionDescriptor.of(JAVA_INT,ADDRESS));
            var result=arena.allocate(ADDRESS);
            check((int)bind("rw_world_create",FunctionDescriptor.of(JAVA_INT,ADDRESS,ADDRESS)).invokeExact(config,result));
            world=result.get(ADDRESS,0);
        } catch (Throwable error) { arena.close(); throw error; }
    }
    private MemorySegment handle() {
        if (world.equals(MemorySegment.NULL)) throw new IllegalStateException("World closed");
        return world;
    }
    public void add(MemorySegment unit) throws Throwable { check((int)add.invokeExact(handle(),sized(unit,UNIT.byteSize()))); }
    public void set(MemorySegment unit) throws Throwable { check((int)set.invokeExact(handle(),sized(unit,UNIT.byteSize()))); }
    public void get(int id,MemorySegment unit,MemorySegment collision) throws Throwable {
        check((int)get.invokeExact(handle(),id,sized(unit,UNIT.byteSize()),sized(collision,COLLISION.byteSize())));
    }
    private void invokeLifecycle(MethodHandle method,int id) throws Throwable {
        MemorySegment pointer=handle();
        ++lifecycleCalls;
        try { check((int)method.invokeExact(pointer,id)); }
        finally { --lifecycleCalls; }
    }
    public void remove(int id) throws Throwable { invokeLifecycle(remove,id); }
    public void step(float delta) throws Throwable {
        MemorySegment pointer=handle();
        ++lifecycleCalls;
        try { check((int)step.invokeExact(pointer,delta)); }
        finally { --lifecycleCalls; }
    }
    /** 以列主序装入完整地图，保留选址需要的物件层资源点。 */
    public void setMapTiles(MemorySegment cells) throws Throwable {
        if (cells.byteSize() % MAP_TILE.byteSize() != 0) throw new IllegalArgumentException("Partial map tile");
        int count = Math.toIntExact(cells.byteSize() / MAP_TILE.byteSize());
        check((int)setMapTiles.invokeExact(handle(), cells, count));
    }
    public void setCostLayer(int type,MemorySegment cells) throws Throwable {
        if (cells.byteSize()%TILE_COST.byteSize()!=0) throw new IllegalArgumentException("Partial tile");
        int size=Math.toIntExact(cells.byteSize()/TILE_COST.byteSize());
        check((int)setCostLayer.invokeExact(handle(),type,cells,size));
    }
    /** 设置活单位的移动类型和受阻状态。 */
    public void setTerrainState(int id,MemorySegment state) throws Throwable {
        check((int)setTerrainState.invokeExact(handle(),id,RwCombat.sized(state,TERRAIN_STATE,false)));
    }
    /** 读取活单位的移动类型和受阻状态。 */
    public void getTerrainState(int id,MemorySegment state) throws Throwable {
        check((int)getTerrainState.invokeExact(handle(),id,RwCombat.sized(state,TERRAIN_STATE,true)));
    }
    /** 设置建筑类别、锚点及两种足迹；刷新阶段由宿主调用。 */
    public void setFootprint(int id,MemorySegment footprint) throws Throwable {
        check((int)setFootprint.invokeExact(handle(),id,sized(footprint,FOOTPRINT.byteSize())));
    }
    /** 按当前活单位重建建筑占位与净空。 */
    public void rebuildBuildings() throws Throwable { check((int)rebuildBuildings.invokeExact(handle())); }
    /** 读取已装入移动层的代价，输出必须覆盖整个地图。 */
    public void getCostLayer(int type,MemorySegment cells) throws Throwable {
        if (cells.byteSize()%TILE_COST.byteSize()!=0) throw new IllegalArgumentException("Partial tile");
        if (cells.isReadOnly()) throw new IllegalArgumentException("Read-only cost buffer");
        check((int)getCostLayer.invokeExact(handle(),type,cells,Math.toIntExact(cells.byteSize()/TILE_COST.byteSize())));
    }
    public void queueUnitPath(int id,MemorySegment target,MemorySegment options) throws Throwable {
        check((int)queueUnitPath.invokeExact(handle(),id,sized(target,VEC2.byteSize()),sized(options,PATH_OPTIONS.byteSize())));
    }
    public void planUnitPath(int id,MemorySegment target,MemorySegment options) throws Throwable {
        check((int)planUnitPath.invokeExact(handle(),id,sized(target,VEC2.byteSize()),sized(options,PATH_OPTIONS.byteSize())));
    }
    public void getUnitPath(int id,MemorySegment state,MemorySegment points) throws Throwable {
        int capacity=Math.toIntExact(points.byteSize()/VEC2.byteSize());
        check((int)getUnitPath.invokeExact(handle(),id,sized(state,PATH_STATE.byteSize()),points,capacity));
    }
    public void setRouteDriver(int id,MemorySegment driver) throws Throwable {
        if (!driver.equals(MemorySegment.NULL)) sized(driver,ROUTE_DRIVER.byteSize());
        check((int)setRouteDriver.invokeExact(handle(),id,driver));
    }
    public void queueMove(int id,MemorySegment order) throws Throwable {
        check((int)queueMove.invokeExact(handle(),id,sized(order,MOVE_ORDER.byteSize())));
    }
    public void clearMoves(int id) throws Throwable { check((int)clearMoves.invokeExact(handle(),id)); }
    public void commandMove(MemorySegment ids,MemorySegment order,int flags) throws Throwable {
        if (ids.byteSize()%4!=0) throw new IllegalArgumentException("Partial unit ID");
        check((int)commandMove.invokeExact(handle(),ids,Math.toIntExact(ids.byteSize()/4),sized(order,MOVE_ORDER.byteSize()),flags));
    }
    public void getQueuedMove(int id,int index,MemorySegment order) throws Throwable {
        check((int)getQueuedMove.invokeExact(handle(),id,index,sized(order,MOVE_ORDER.byteSize())));
    }
    public void formMoves(MemorySegment ids,boolean loose) throws Throwable {
        if (ids.byteSize()%4!=0) throw new IllegalArgumentException("Partial unit ID");
        check((int)formMoves.invokeExact(handle(),ids,Math.toIntExact(ids.byteSize()/4),loose ? 1 : 0));
    }
    public void getFormation(int id,MemorySegment state) throws Throwable {
        check((int)getFormation.invokeExact(handle(),id,sized(state,FORMATION.byteSize())));
    }
    public void getMove(int id,MemorySegment status) throws Throwable {
        check((int)getMove.invokeExact(handle(),id,sized(status,MOVE_STATUS.byteSize())));
    }
    public void setHealth(int id,MemorySegment health) throws Throwable {
        check((int)setHealth.invokeExact(handle(),id,RwCombat.sized(health,RwCombat.HEALTH,false)));
    }
    public void getHealth(int id,MemorySegment health) throws Throwable {
        check((int)getHealth.invokeExact(handle(),id,RwCombat.sized(health,RwCombat.HEALTH,true)));
    }
    public void healthDamage(int id,float amount,MemorySegment factors,int attackerId,MemorySegment result) throws Throwable {
        check((int)healthDamage.invokeExact(handle(),id,amount,RwCombat.factors(factors),attackerId,
            RwCombat.sized(result,RwCombat.RESULT,true)));
    }
    public void healthRepair(int id,float amount,MemorySegment factors) throws Throwable {
        check((int)healthRepair.invokeExact(handle(),id,amount,RwCombat.factors(factors)));
    }
    public void enableLifecycle(int id,int policy,boolean registered) throws Throwable {
        check((int)enableLifecycle.invokeExact(handle(),id,policy,registered ? 1 : 0));
    }
    /** 装入每槽保活标志和解绑后的类型碰撞能力。 */
    public void configureAttachments(int id,MemorySegment keepAlive,boolean collidable) throws Throwable {
        if (keepAlive.byteSize()%4!=0) throw new IllegalArgumentException("Partial slot flag");
        int count=Math.toIntExact(keepAlive.byteSize()/4);
        check((int)configureAttachments.invokeExact(handle(),id,keepAlive,count,collidable ? 1 : 0));
    }
    /** 将存活子单位挂入父的空槽。 */
    public void attach(int parentId,int childId,int slot) throws Throwable {
        check((int)attach.invokeExact(handle(),parentId,childId,slot));
    }
    /** 解除子单位当前挂载，最近挂载时间保持不变。 */
    public void detach(int childId) throws Throwable { check((int)detach.invokeExact(handle(),childId)); }
    /** 读取双向关系和全部定义槽；输出缓冲必须可写。 */
    public void getAttachments(int id,MemorySegment state,MemorySegment slots) throws Throwable {
        if (slots.byteSize()%ATTACHMENT_SLOT.byteSize()!=0) throw new IllegalArgumentException("Partial attachment slot");
        if (slots.isReadOnly()) throw new IllegalArgumentException("Read-only attachment slots");
        int count=Math.toIntExact(slots.byteSize()/ATTACHMENT_SLOT.byteSize());
        check((int)getAttachments.invokeExact(handle(),id,RwCombat.sized(state,ATTACHMENT,true),slots,count));
    }
    /** 复制类型监听器和能量；监听器数组须容纳 state 指定的数量。 */
    public void setEvents(int id,MemorySegment state,MemorySegment listeners) throws Throwable {
        RwCombat.sized(state,EVENT_STATE,false);
        long count=Integer.toUnsignedLong(state.get(JAVA_INT,8));
        if (count>0) RwCombat.sized(listeners,MemoryLayout.sequenceLayout(count,EVENT_LISTENER),false);
        check((int)setEvents.invokeExact(handle(),id,state,listeners));
    }
    /** 读取类型状态和监听器；容量不足时 state 已写入所需数量，随后抛出状态异常。 */
    public void getEvents(int id,MemorySegment state,MemorySegment listeners) throws Throwable {
        if (listeners.byteSize()%EVENT_LISTENER.byteSize()!=0) throw new IllegalArgumentException("Partial event listener");
        int count=Math.toIntExact(listeners.byteSize()/EVENT_LISTENER.byteSize());
        if (count>0) RwCombat.sized(listeners,MemoryLayout.sequenceLayout(count,EVENT_LISTENER),true);
        check((int)getEvents.invokeExact(handle(),id,RwCombat.sized(state,EVENT_STATE,true),listeners,count));
    }
    /** 返回当前延迟队列条数。 */
    public int eventCount() throws Throwable { return (int)eventCount.invokeExact(handle()); }
    /** 按入队顺序读取一项，实际处理顺序由 C 事件处理器决定。 */
    public void eventAt(int ordinal,MemorySegment event) throws Throwable {
        check((int)eventAt.invokeExact(handle(),ordinal,RwCombat.sized(event,QUEUED_EVENT,true)));
    }
    /** 入队匹配监听器；sourceId 为零表示没有事件源。 */
    public void emitEvent(int id,int event,int sourceId) throws Throwable {
        check((int)emitEvent.invokeExact(handle(),id,event,sourceId));
    }
    /** 处理全部延迟轮次；失败时 C 世界保留处理前状态。 */
    public void processEvents() throws Throwable { check((int)processEvents.invokeExact(handle())); }
    /** 在首次挂载前装入全部槽的空间变换。 */
    public void setAttachmentTransforms(int id,MemorySegment transforms) throws Throwable {
        if (transforms.byteSize()%ATTACHMENT_TRANSFORM.byteSize()!=0) throw new IllegalArgumentException("Partial transform");
        int count=Math.toIntExact(transforms.byteSize()/ATTACHMENT_TRANSFORM.byteSize());
        RwCombat.sized(transforms,MemoryLayout.sequenceLayout(count,ATTACHMENT_TRANSFORM),false);
        check((int)setAttachmentTransforms.invokeExact(handle(),id,transforms,count));
    }
    /** 首次挂载前装入全部槽的目标赋值规则，不执行武器资格判断。 */
    public void setAttachmentTargets(int id,MemorySegment flags) throws Throwable {
        if (flags.byteSize()%4!=0) throw new IllegalArgumentException("Partial target flags");
        int count=Math.toIntExact(flags.byteSize()/4);
        RwCombat.sized(flags,MemoryLayout.sequenceLayout(count,JAVA_INT),false);
        check((int)setAttachmentTargets.invokeExact(handle(),id,flags,count));
    }
    /** 装入索敌计时，不执行计时递减。 */
    public void setTargetTimer(int id,float timer) throws Throwable { check((int)setTargetTimer.invokeExact(handle(),id,timer)); }
    /** 读取世界持有的索敌计时。 */
    public void getTargetTimer(int id,MemorySegment timer) throws Throwable {
        check((int)getTargetTimer.invokeExact(handle(),id,RwCombat.sized(timer,JAVA_FLOAT,true)));
    }
    /** 装入原版目标阶段攻击计时，不校验或选择攻击目标。 */
    public void setAttackTimer(int id,float timer) throws Throwable { check((int)setAttackTimer.invokeExact(handle(),id,timer)); }
    /** 读取世界持有的原版目标阶段攻击计时。 */
    public void getAttackTimer(int id,MemorySegment timer) throws Throwable {
        check((int)getAttackTimer.invokeExact(handle(),id,RwCombat.sized(timer,JAVA_FLOAT,true)));
    }
    /** 装入真实运输父引用，0 清空；不会改变货舱或挂载关系。 */
    public void setTransportParent(int id,int parentId) throws Throwable {
        check((int)setTransportParent.invokeExact(handle(),id,parentId));
    }
    /** 读取已装入的运输父引用，未装入时返回 NOT_FOUND 错误。 */
    public void getTransportParent(int id,MemorySegment parentId) throws Throwable {
        check((int)getTransportParent.invokeExact(handle(),id,RwCombat.sized(parentId,JAVA_INT,true)));
    }
    /** 复制运输规则。标签依次为自身和接收标签，没有标签时传 MemorySegment.NULL。 */
    public void setTransportRules(int id,MemorySegment rules,MemorySegment tags) throws Throwable {
        RwCombat.sized(rules,TRANSPORT_RULES,false);
        long count=Integer.toUnsignedLong(word(rules,4))+Integer.toUnsignedLong(word(rules,5));
        if (count>0) RwCombat.sized(tags,MemoryLayout.sequenceLayout(count,JAVA_INT),false);
        check((int)setTransportRules.invokeExact(handle(),id,rules,tags));
    }
    /** 读取当前有符号占格数。 */
    public void cargoSlotsUsed(int id,MemorySegment used) throws Throwable {
        check((int)cargoSlotsUsed.invokeExact(handle(),id,RwCombat.sized(used,JAVA_INT,true)));
    }
    /** 只读检查装载资格，输出 0 或 1。 */
    public void canLoadCargo(int parentId,int childId,boolean allowOtherTeam,MemorySegment allowed) throws Throwable {
        check((int)canLoadCargo.invokeExact(handle(),parentId,childId,allowOtherTeam ? 1:0,
            RwCombat.sized(allowed,JAVA_INT,true)));
    }
    /** 资格通过时装入并输出 1，拒绝时保持世界不变并输出 0。 */
    public void tryLoadCargo(int parentId,int childId,boolean allowOtherTeam,MemorySegment loaded) throws Throwable {
        check((int)tryLoadCargo.invokeExact(handle(),parentId,childId,allowOtherTeam ? 1:0,
            RwCombat.sized(loaded,JAVA_INT,true)));
    }
    /** 跳过容量和资格判断，装入后按规则换队并通知双方。 */
    public void loadCargoUnchecked(int parentId,int childId) throws Throwable {
        check((int)loadCargoUnchecked.invokeExact(handle(),parentId,childId));
    }

    /** 运输父匹配时移出并通知双方，保持原位置和订单。 */
    public void removeCargo(int parentId,int childId) throws Throwable {
        check((int)removeCargo.invokeExact(handle(),parentId,childId));
    }

    public void setUnloadRules(int id,MemorySegment rules) throws Throwable {
        check((int)setUnloadRules.invokeExact(handle(),id,RwCombat.sized(rules,UNLOAD_RULES,false)));
    }

    public void getUnloadState(int id,MemorySegment state) throws Throwable {
        check((int)getUnloadState.invokeExact(handle(),id,RwCombat.sized(state,UNLOAD_STATE,true)));
    }

    /** 受阻时将指定对象追加到舱尾并输出 0，错误回滚且不写输出。 */
    public void unloadCargo(int parentId,int childId,boolean force,boolean negativeSide,MemorySegment unloaded) throws Throwable {
        check((int)unloadCargo.invokeExact(handle(),parentId,childId,force ? 1:0,negativeSide ? 1:0,
            RwCombat.sized(unloaded,JAVA_INT,true)));
    }

    public void unloadLastCargo(int parentId,boolean force,MemorySegment unloaded) throws Throwable {
        check((int)unloadLastCargo.invokeExact(handle(),parentId,force ? 1:0,RwCombat.sized(unloaded,JAVA_INT,true)));
    }

    /** 复制有序货舱快照，不改变运输引用或派发装卸事件。 */
    public void setCargo(int id,MemorySegment ids) throws Throwable {
        if (ids.byteSize()%4!=0) throw new IllegalArgumentException("Partial cargo ID");
        int count=Math.toIntExact(ids.byteSize()/4);
        if (count>0) RwCombat.sized(ids,MemoryLayout.sequenceLayout(count,JAVA_INT),false);
        check((int)setCargo.invokeExact(handle(),id,ids,count));
    }
    /** 读取有序货舱；容量不足时 count 写入实际数量，随后抛出状态异常。 */
    public void getCargo(int id,MemorySegment count,MemorySegment ids) throws Throwable {
        if (ids.byteSize()%4!=0) throw new IllegalArgumentException("Partial cargo ID");
        int capacity=Math.toIntExact(ids.byteSize()/4);
        if (capacity>0) RwCombat.sized(ids,MemoryLayout.sequenceLayout(capacity,JAVA_INT),true);
        check((int)getCargo.invokeExact(handle(),id,RwCombat.sized(count,JAVA_INT,true),ids,capacity));
    }
    /**
     * 按货舱顺序清运输引用并重定位；不会同步执行货物死亡或卸载事件。
     * @param id 载具 ID
     * @param killContents 是否仅将货物生命值设为 -1，等待死亡检查
     * @throws Throwable C 状态错误或 FFM 调用失败；C 状态错误时整批回滚
     */
    public void clearCargo(int id,boolean killContents) throws Throwable {
        check((int)clearCargo.invokeExact(handle(),id,killContents ? 1:0));
    }
    /**
     * 设置自动清舱动态 KILL 回调；回调和 context 传 null 或 MemorySegment.NULL 时使用空指针。
     * upcall stub 与 context 的生命周期必须覆盖后续清舱调用，且回调不得重入此 world 的写入 API。
     * @param id 载具 ID
     * @param callback 返回 0/1 或负错误码的同步 upcall stub；null 清除条件
     * @param context 传给回调的借用指针，清除条件时必须为空
     * @throws Throwable 参数无效、C 状态错误或 FFM 调用失败
     */
    public void setCargoCondition(int id,MemorySegment callback,MemorySegment context) throws Throwable {
        MemorySegment callbackPointer=callback == null ? MemorySegment.NULL : callback;
        MemorySegment contextPointer=context == null ? MemorySegment.NULL : context;
        check((int)setCargoCondition.invokeExact(handle(),id,callbackPointer,contextPointer));
    }
    private static int slotCount(MemorySegment values) {
        if (values.byteSize() % JAVA_INT.byteSize() != 0) {
            throw new IllegalArgumentException("Partial attachment slot");
        }
        int count = Math.toIntExact(values.byteSize() / JAVA_INT.byteSize());
        RwCombat.sized(values, MemoryLayout.sequenceLayout(count, JAVA_INT), false);
        return count;
    }
    /** 首次挂载前设置每槽是否从货舱自动补槽。 */
    public void setAttachmentCargo(int id,MemorySegment enabled) throws Throwable {
        check((int) setAttachmentCargo.invokeExact(handle(), id, enabled, slotCount(enabled)));
    }
    /**
     * 在首次挂载前设置建造进度继承规则。
     * @param id 父单位 ID
     * @param enabled 每槽一个 0 或 1，默认全开
     * @throws Throwable 缓冲无效或本机调用失败
     */
    public void setAttachmentBuild(int id, MemorySegment enabled) throws Throwable {
        check((int) setAttachmentBuild.invokeExact(handle(), id, enabled, slotCount(enabled)));
    }
    /** 首次挂载前设置各槽是否保留子单位队伍，每槽一个 0 或 1，默认全关。 */
    public void setAttachmentKeepTeam(int id, MemorySegment enabled) throws Throwable {
        check((int) setAttachmentKeepTeam.invokeExact(handle(), id, enabled, slotCount(enabled)));
    }

    public void setAttachmentUnloadPosition(int id, MemorySegment enabled) throws Throwable {
        check((int) setAttachmentUnloadPosition.invokeExact(handle(), id, enabled, slotCount(enabled)));
    }
    /**
     * 逆序挂载新建子单位，成功挂载后统一更新一次父组件。
     * @param id 父单位 ID
     * @param childIds 每槽一个子单位 ID，0 表示跳过
     * @throws Throwable 缓冲无效或本机调用失败，整批回滚
     */
    public void attachCreated(int id, MemorySegment childIds) throws Throwable {
        check((int) attachCreated.invokeExact(handle(), id, childIds, slotCount(childIds)));
    }
    /**
     * 跨越完工阈值时重新登记活单位，保留已结算进度。
     * @param id 已启用生命周期的活单位 ID
     * @param progress 主建造进度
     * @throws Throwable 进度无效或本机调用失败
     */
    public void setBuildProgress(int id, float progress) throws Throwable {
        check((int) setBuildProgress.invokeExact(handle(), id, progress));
    }
    /**
     * 装入独立于主进度的已结算建造进度。
     * @param id 单位 ID
     * @param progress 已结算进度
     * @throws Throwable 进度无效或本机调用失败
     */
    public void setPaidBuildProgress(int id, float progress) throws Throwable {
        check((int) setPaidBuildProgress.invokeExact(handle(), id, progress));
    }
    /**
     * 读取已结算建造进度。
     * @param id 单位 ID
     * @param progress 接收单个 float 的可写缓冲
     * @throws Throwable 缓冲无效或本机调用失败
     */
    public void getPaidBuildProgress(int id, MemorySegment progress) throws Throwable {
        check((int) getPaidBuildProgress.invokeExact(handle(), id, RwCombat.sized(progress, JAVA_FLOAT, true)));
    }
    /** 按当前时钟更新一个父单位；step 已自动调用，不应重复执行。 */
    public void updateAttachments(int id) throws Throwable { check((int)updateAttachments.invokeExact(handle(),id)); }
    /** 设置世界持有的单位高度。 */
    public void setHeight(int id,float height) throws Throwable { check((int)setHeight.invokeExact(handle(),id,height)); }
    /** 读取单位高度，包括仍被引用的残骸。 */
    public void getHeight(int id,MemorySegment height) throws Throwable {
        check((int)getHeight.invokeExact(handle(),id,RwCombat.sized(height,JAVA_FLOAT,true)));
    }
    /**
     * 装入死亡坠落快照，后续由 {@link #step(float)} 推进。
     * @param id 已启用生命周期的非建筑对象 ID
     * @param state 六字段 {@link #DEATH_FALL} 布局；高度通过 setHeight 装入
     * @throws Throwable 缓冲无效、C 状态校验失败或原生调用失败
     */
    public void setDeathFall(int id,MemorySegment state) throws Throwable {
        check((int)setDeathFall.invokeExact(handle(),id,RwCombat.sized(state,DEATH_FALL,false)));
    }
    /**
     * 读取坠落快照，包括仍被引用的移除对象。
     * @param id 对象 ID
     * @param state 可写的 {@link #DEATH_FALL} 输出缓冲
     * @throws Throwable 未装入快照、缓冲无效或原生调用失败
     */
    public void getDeathFall(int id,MemorySegment state) throws Throwable {
        check((int)getDeathFall.invokeExact(handle(),id,RwCombat.sized(state,DEATH_FALL,true)));
    }
    public void setTargets(int id,MemorySegment state,MemorySegment ids) throws Throwable {
        RwCombat.sized(state,RwCombat.TARGETS,false);
        long count=Integer.toUnsignedLong(state.get(JAVA_INT,8));
        if (count>0) RwCombat.sized(ids,MemoryLayout.sequenceLayout(count,JAVA_INT),false);
        check((int)setTargets.invokeExact(handle(),id,state,ids));
    }
    public void getTargets(int id,MemorySegment state,MemorySegment ids) throws Throwable {
        if (ids.byteSize()%4!=0) throw new IllegalArgumentException("Partial target ID");
        int count=Math.toIntExact(ids.byteSize()/4);
        if (count>0) RwCombat.sized(ids,MemoryLayout.sequenceLayout(count,JAVA_INT),true);
        check((int)getTargets.invokeExact(handle(),id,RwCombat.sized(state,RwCombat.TARGETS,true),ids,count));
    }

    /**
     * 复制目标配置，单位的目标更新资格由 {@link #AUTO_TARGET} 控制。
     * @param id 世界保留的单位 ID
     * @param profile 满足 {@link RwCombat#TARGET_PROFILE} 的本机缓冲
     * @throws Throwable 缓冲无效或原生调用失败时抛出
     */
    public void setTargetProfile(int id,MemorySegment profile) throws Throwable {
        check((int)setTargetProfile.invokeExact(handle(),id,RwCombat.sized(profile,RwCombat.TARGET_PROFILE,false)));
    }

    /**
     * 读取已提交的目标配置。
     * @param id 世界保留的单位 ID
     * @param profile 满足 {@link RwCombat#TARGET_PROFILE} 的可写本机缓冲
     * @throws Throwable 缓冲无效或原生调用失败时抛出
     */
    public void getTargetProfile(int id,MemorySegment profile) throws Throwable {
        check((int)getTargetProfile.invokeExact(handle(),id,RwCombat.sized(profile,RwCombat.TARGET_PROFILE,true)));
    }

    private static MemorySegment turretArray(MemorySegment states,MemoryLayout layout,boolean writable) {
        if (states.byteSize()==0) return MemorySegment.NULL;
        if (states.byteSize()%layout.byteSize()!=0) throw new IllegalArgumentException("Partial turret state");
        return RwCombat.sized(states,layout,writable);
    }

    /** 装入世界持有的炮塔转向状态和单位局部挂点数组。 */
    public void setTurrets(int id,MemorySegment states) throws Throwable {
        states=turretArray(states,RwCombat.TURRET_STATE,false);
        int count=Math.toIntExact(states.byteSize()/RwCombat.TURRET_STATE.byteSize());
        check((int)setTurrets.invokeExact(handle(),id,states,count));
    }
    /** 读取世界持有的炮塔状态，count 接收实际数量。 */
    public void getTurrets(int id,MemorySegment states,MemorySegment count) throws Throwable {
        states=turretArray(states,RwCombat.TURRET_STATE,true);
        int capacity=Math.toIntExact(states.byteSize()/RwCombat.TURRET_STATE.byteSize());
        check((int)getTurrets.invokeExact(handle(),id,states,capacity,
            RwCombat.sized(count,JAVA_INT,true)));
    }
    /**
     * 对已有目标槽和运动状态启用逐帧转向。
     * @param id 单位 ID
     * @param runtime 每个实际炮塔一个完整的 {@link RwCombat#TURRET_RUNTIME}，空段关闭调度
     * @throws Throwable 缓冲、数量或原生调用无效时抛出
     */
    public void setTurretRuntime(int id,MemorySegment runtime) throws Throwable {
        runtime=turretArray(runtime,RwCombat.TURRET_RUNTIME,false);
        int count=Math.toIntExact(runtime.byteSize()/RwCombat.TURRET_RUNTIME.byteSize());
        check((int)setTurretRuntime.invokeExact(handle(),id,runtime,count));
    }
    /**
     * 读取已提交的逐槽状态。
     * @param id 单位 ID
     * @param runtime 可写的逐槽本机数组
     * @param count 实际槽数的输出缓冲
     * @throws Throwable 缓冲无效、容量不足或原生调用失败时抛出
     */
    public void getTurretRuntime(int id,MemorySegment runtime,MemorySegment count) throws Throwable {
        runtime=turretArray(runtime,RwCombat.TURRET_RUNTIME,true);
        int capacity=Math.toIntExact(runtime.byteSize()/RwCombat.TURRET_RUNTIME.byteSize());
        check((int)getTurretRuntime.invokeExact(handle(),id,runtime,capacity,
            RwCombat.sized(count,JAVA_INT,true)));
    }
    /** 每个实际炮塔对应一个 {@link RwCombat#WEAPON_STATE}，空数组卸除武器。 */
    public void setWeapons(int id,MemorySegment weapons) throws Throwable {
        weapons=turretArray(weapons,RwCombat.WEAPON_STATE,false);
        int count=Math.toIntExact(weapons.byteSize()/RwCombat.WEAPON_STATE.byteSize());
        check((int)setWeapons.invokeExact(handle(),id,weapons,count));
    }
    /** 读取已提交的武器槽，count 接收实际数量。 */
    public void getWeapons(int id,MemorySegment weapons,MemorySegment count) throws Throwable {
        weapons=turretArray(weapons,RwCombat.WEAPON_STATE,true);
        int capacity=Math.toIntExact(weapons.byteSize()/RwCombat.WEAPON_STATE.byteSize());
        check((int)getWeapons.invokeExact(handle(),id,weapons,capacity,RwCombat.sized(count,JAVA_INT,true)));
    }
    /** 更新后续射击所用的对局种子。 */
    public void setRandomSeed(int seed) throws Throwable { check((int)setRandomSeed.invokeExact(handle(),seed)); }
    /** 读取当前对局种子。 */
    public void getRandomSeed(MemorySegment seed) throws Throwable {
        check((int)getRandomSeed.invokeExact(handle(),RwCombat.sized(seed,JAVA_INT,true)));
    }
    /** 装入单位的 {@link RwCombat#COMBAT_STATS}。 */
    public void setCombatStats(int id,MemorySegment stats) throws Throwable {
        check((int)setCombatStats.invokeExact(handle(),id,RwCombat.sized(stats,RwCombat.COMBAT_STATS,false)));
    }
    /** 读取单位的 {@link RwCombat#COMBAT_STATS}。 */
    public void getCombatStats(int id,MemorySegment stats) throws Throwable {
        check((int)getCombatStats.invokeExact(handle(),id,RwCombat.sized(stats,RwCombat.COMBAT_STATS,true)));
    }
    /** 已提交帧的在途弹体数量。 */
    public int projectileCount() throws Throwable { return (int)projectileCount.invokeExact(handle()); }
    /** 按发射顺序从零开始读取 {@link RwCombat#PROJECTILE_STATE}。 */
    public void projectileAt(int ordinal,MemorySegment shot) throws Throwable {
        check((int)projectileAt.invokeExact(handle(),ordinal,RwCombat.sized(shot,RwCombat.PROJECTILE_STATE,true)));
    }
    /** 目标 ID 为零时，读取发射时确定的地面坐标 {@link #VEC2}。 */
    public void projectileGroundAt(int ordinal,MemorySegment ground) throws Throwable {
        check((int)projectileGroundAt.invokeExact(handle(),ordinal,RwCombat.sized(ground,VEC2,true)));
    }
    /** 读取同一序号在途弹体的 {@link RwCombat#PROJECTILE_FLIGHT}。 */
    public void projectileFlightAt(int ordinal,MemorySegment flight) throws Throwable {
        check((int)projectileFlightAt.invokeExact(handle(),ordinal,RwCombat.sized(flight,RwCombat.PROJECTILE_FLIGHT,true)));
    }
    /** 每个武器槽对应一个 {@link RwCombat#WEAPON_AMMO}，空数组清空弹种。 */
    public void setAmmo(int id,MemorySegment ammo) throws Throwable {
        ammo=turretArray(ammo,RwCombat.WEAPON_AMMO,false);
        int count=Math.toIntExact(ammo.byteSize()/RwCombat.WEAPON_AMMO.byteSize());
        check((int)setAmmo.invokeExact(handle(),id,ammo,count));
    }
    /** 读取各槽弹种，count 接收实际数量。 */
    public void getAmmo(int id,MemorySegment ammo,MemorySegment count) throws Throwable {
        ammo=turretArray(ammo,RwCombat.WEAPON_AMMO,true);
        int capacity=Math.toIntExact(ammo.byteSize()/RwCombat.WEAPON_AMMO.byteSize());
        check((int)getAmmo.invokeExact(handle(),id,ammo,capacity,RwCombat.sized(count,JAVA_INT,true)));
    }
    /** 每个武器槽对应一个 {@link RwCombat#WEAPON_AREA}，空数组清空配置。 */
    public void setWeaponArea(int id,MemorySegment area) throws Throwable {
        area=turretArray(area,RwCombat.WEAPON_AREA,false);
        int count=Math.toIntExact(area.byteSize()/RwCombat.WEAPON_AREA.byteSize());
        check((int)setWeaponArea.invokeExact(handle(),id,area,count));
    }
    /** 读取各槽范围效果，count 接收实际数量。 */
    public void getWeaponArea(int id,MemorySegment area,MemorySegment count) throws Throwable {
        area=turretArray(area,RwCombat.WEAPON_AREA,true);
        int capacity=Math.toIntExact(area.byteSize()/RwCombat.WEAPON_AREA.byteSize());
        check((int)getWeaponArea.invokeExact(handle(),id,area,capacity,RwCombat.sized(count,JAVA_INT,true)));
    }
    /** 读取 {@link RwCombat#PROJECTILE_AREA} 及首次命中顺序的单位 ID，容量不足时仍写出范围状态。 */
    public void projectileAreaAt(int ordinal,MemorySegment area,MemorySegment hitIds) throws Throwable {
        hitIds=turretArray(hitIds,JAVA_INT,true);
        int capacity=Math.toIntExact(hitIds.byteSize()/JAVA_INT.byteSize());
        check((int)projectileAreaAt.invokeExact(handle(),ordinal,RwCombat.sized(area,RwCombat.PROJECTILE_AREA,true),
                                               hitIds,capacity));
    }
    public void getObject(int id,MemorySegment state) throws Throwable {
        if (state.address()%OBJECT.byteAlignment()!=0) throw new IllegalArgumentException("Unaligned object buffer");
        check((int)getObject.invokeExact(handle(),id,RwCombat.sized(state,OBJECT,true)));
    }
    public int objectCount() throws Throwable { return (int)objectCount.invokeExact(handle()); }
    public void objectIdAt(int ordinal,MemorySegment id) throws Throwable {
        check((int)objectIdAt.invokeExact(handle(),ordinal,RwCombat.sized(id,JAVA_INT,true)));
    }
    public void teamUnitCounts(int team,MemorySegment counts) throws Throwable {
        check((int)teamUnitCounts.invokeExact(handle(),team,RwCombat.sized(counts,TEAM_UNIT_COUNTS,true)));
    }
    public void kill(int id) throws Throwable { invokeLifecycle(kill,id); }
    public void checkDeath(int id) throws Throwable { invokeLifecycle(checkDeath,id); }
    public void removeWreck(int id) throws Throwable { invokeLifecycle(removeWreck,id); }
    public void removeObject(int id) throws Throwable { invokeLifecycle(removeObject,id); }
    public void damage(int id,float amount,MemorySegment factors,int attackerId,MemorySegment result) throws Throwable {
        MemorySegment pointer=handle();
        ++lifecycleCalls;
        try {
            check((int)damage.invokeExact(pointer,id,amount,RwCombat.factors(factors),attackerId,
                RwCombat.sized(result,RwCombat.RESULT,true)));
        } finally { --lifecycleCalls; }
    }
    public void collide(float delta,int time,int tick) throws Throwable {
        check((int)collide.invokeExact(handle(),delta,time,tick));
    }
    public int count() throws Throwable { return (int)count.invokeExact(handle()); }
    public void idAt(int ordinal,MemorySegment id) throws Throwable {
        check((int)idAt.invokeExact(handle(),ordinal,sized(id,4)));
    }
    public void clock(MemorySegment time,MemorySegment tick) throws Throwable {
        check((int)clock.invokeExact(handle(),sized(time,4),sized(tick,4)));
    }
    /** 为指定队伍装入 {@link #TEAM_ECONOMY}。 */
    public void setTeamEconomy(int team,MemorySegment state) throws Throwable {
        check((int)setTeamEconomy.invokeExact(handle(),team,RwCombat.sized(state,TEAM_ECONOMY,false)));
    }
    /** 读取队伍的已提交资金与计数。 */
    public void getTeamEconomy(int team,MemorySegment state) throws Throwable {
        check((int)getTeamEconomy.invokeExact(handle(),team,RwCombat.sized(state,TEAM_ECONOMY,true)));
    }
    /** 设置有效收入倍率。 */
    public void setIncomeMultiplier(float multiplier) throws Throwable {
        check((int)setIncomeMultiplier.invokeExact(handle(),multiplier));
    }
    /** 将当前收入倍率写入一个 float。 */
    public void getIncomeMultiplier(MemorySegment multiplier) throws Throwable {
        check((int)getIncomeMultiplier.invokeExact(handle(),RwCombat.sized(multiplier,JAVA_FLOAT,true)));
    }
    /** 装入资源建筑的 {@link #INCOME_STATE}。 */
    public void setIncome(int id,MemorySegment income) throws Throwable {
        check((int)setIncome.invokeExact(handle(),id,RwCombat.sized(income,INCOME_STATE,false)));
    }
    /** 读取建筑收入计时与类型。 */
    public void getIncome(int id,MemorySegment income) throws Throwable {
        check((int)getIncome.invokeExact(handle(),id,RwCombat.sized(income,INCOME_STATE,true)));
    }
    /** 购买或取消指定升级，accepted 返回 1 表示订单变更成功。 */
    public void tryUpgrade(int id, int targetLevel, boolean cancel, MemorySegment accepted) throws Throwable {
        int flag = cancel ? 1 : 0;
        check((int)tryUpgrade.invokeExact(handle(), id, targetLevel, flag, RwCombat.sized(accepted, JAVA_INT, true)));
    }
    /** 为随包三级矿机排入或取消超频、强化、退回普通形态的命令。 */
    public void tryConvertExtractor(int id, int targetKind, boolean cancel, MemorySegment accepted) throws Throwable {
        int flag = cancel ? 1 : 0;
        check((int)tryConvertExtractor.invokeExact(handle(), id, targetKind, flag, RwCombat.sized(accepted, JAVA_INT, true)));
    }
    /** 读取指定换型订单的目标类型，其他工厂订单返回 0。 */
    public void getQueuedExtractorKind(int id, int index, MemorySegment kind) throws Throwable {
        check((int)getQueuedExtractorKind.invokeExact(handle(), id, index, RwCombat.sized(kind, JAVA_INT, true)));
    }
    /** 读取指定建筑的 {@link #UPGRADE_STATE}。 */
    public void getUpgrade(int id, MemorySegment state) throws Throwable {
        check((int)getUpgrade.invokeExact(handle(), id, RwCombat.sized(state, UPGRADE_STATE, true)));
    }
    /** 设置生产上限，已入队的订单继续执行。 */
    public void setTeamUnitLimit(int team, int limit) throws Throwable {
        check((int)setTeamUnitLimit.invokeExact(handle(), team, limit));
    }
    /** 读取队伍的 {@link #TEAM_POPULATION}。 */
    public void getTeamPopulation(int team, MemorySegment population) throws Throwable {
        check((int)getTeamPopulation.invokeExact(handle(), team, RwCombat.sized(population, TEAM_POPULATION, true)));
    }
    /** 向指挥中心追加或取消一项建造者订单，操作成功时 accepted 为 1。 */
    public void tryProduceBuilder(int id, boolean cancel, MemorySegment accepted) throws Throwable {
        int flag = cancel ? 1 : 0;
        check((int)tryProduceBuilder.invokeExact(handle(), id, flag, RwCombat.sized(accepted, JAVA_INT, true)));
    }
    /** 设置指挥中心集结点，传 {@link MemorySegment#NULL} 清除。 */
    public void setRally(int id, MemorySegment point) throws Throwable {
        if (!point.equals(MemorySegment.NULL)) {
            RwCombat.sized(point, VEC2, false);
        }
        check((int)setRally.invokeExact(handle(), id, point));
    }
    /** 读取单位的 {@link #FACTORY_STATE}。 */
    public void getFactory(int id, MemorySegment state) throws Throwable {
        check((int)getFactory.invokeExact(handle(), id, RwCombat.sized(state, FACTORY_STATE, true)));
    }
    /** 读取生产单位的工厂 ID，宿主直接加入的单位返回 0。 */
    public void getProducerId(int id, MemorySegment producer) throws Throwable {
        check((int)getProducerId.invokeExact(handle(), id, RwCombat.sized(producer, JAVA_INT, true)));
    }
    /** 给建造者下达施工或修复命令，append 控制追加或替换。 */
    public void commandRepair(int id, int targetId, boolean append) throws Throwable {
        int flag = append ? 1 : 0;
        check((int)commandRepair.invokeExact(handle(), id, targetId, flag));
    }
    /** 读取队列内指定订单的修复目标 ID，其他订单返回 0。 */
    public void getQueuedRepairTarget(int id, int index, MemorySegment targetId) throws Throwable {
        check((int)getQueuedRepairTarget.invokeExact(handle(), id, index, RwCombat.sized(targetId, JAVA_INT, true)));
    }
    /** 回收同队的资源建筑，append 控制追加或替换。 */
    public void commandReclaim(int id, int targetId, boolean append) throws Throwable {
        int flag = append ? 1 : 0;
        check((int)commandReclaim.invokeExact(handle(), id, targetId, flag));
    }
    /** 读取队列内指定订单的回收目标 ID，其他订单返回 0。 */
    public void getQueuedReclaimTarget(int id, int index, MemorySegment targetId) throws Throwable {
        check((int)getQueuedReclaimTarget.invokeExact(handle(), id, index, RwCombat.sized(targetId, JAVA_INT, true)));
    }
    /** 读取建造者的 {@link #BUILDER_STATE}。 */
    public void getBuilder(int id, MemorySegment state) throws Throwable {
        check((int)getBuilder.invokeExact(handle(), id, RwCombat.sized(state, BUILDER_STATE, true)));
    }
    /** 设置按施工进度支付的总额，0 关闭分批支付。 */
    public void setBuildCost(int id, int credits) throws Throwable {
        check((int)setBuildCost.invokeExact(handle(), id, credits));
    }
    /** 读取目标建筑的分批支付总额。 */
    public void getBuildCost(int id, MemorySegment credits) throws Throwable {
        check((int)getBuildCost.invokeExact(handle(), id, RwCombat.sized(credits, JAVA_INT, true)));
    }
    /** 读取队伍的 {@link #TEAM_BUILD_STATE}。 */
    public void getTeamBuildState(int team, MemorySegment state) throws Throwable {
        check((int)getTeamBuildState.invokeExact(handle(), team, RwCombat.sized(state, TEAM_BUILD_STATE, true)));
    }
    /** 在世界坐标处建造矿机或资源制造仪，append 控制追加或替换。 */
    public void commandBuild(int id, int kind, MemorySegment point, boolean append) throws Throwable {
        int flag = append ? 1 : 0;
        check((int)commandBuild.invokeExact(handle(), id, kind, RwCombat.sized(point, VEC2, false), flag));
    }
    /** 读取队列中指定订单的待建类型，其他订单返回 0。 */
    public void getQueuedBuildKind(int id, int index, MemorySegment kind) throws Throwable {
        check((int)getQueuedBuildKind.invokeExact(handle(), id, index, RwCombat.sized(kind, JAVA_INT, true)));
    }
    /** 读取建造者最近一次开工扣费失败的时间，初始和成功开工后为 -9999。 */
    public void getBuildFailureMs(int id, MemorySegment timeMs) throws Throwable {
        check((int)getBuildFailureMs.invokeExact(handle(), id, RwCombat.sized(timeMs, JAVA_INT, true)));
    }
    /** 直接调整余额，增量跳过收入倍率。 */
    public void addCredits(int team,float amount) throws Throwable {
        check((int)addCredits.invokeExact(handle(),team,amount));
    }
    /** 使用实际余额支付，paid 接收 1 或 0。 */
    public void trySpendCredits(int team,double amount,MemorySegment paid) throws Throwable {
        check((int)trySpendCredits.invokeExact(handle(),team,amount,RwCombat.sized(paid,JAVA_INT,true)));
    }
    /**
     * 读取状态哈希编码版本。
     * @return 独立于 ABI 的编码版本
     * @throws Throwable 世界已关闭或原生调用失败
     */
    public int stateHashVersion() throws Throwable {
        handle();
        return (int)stateHashVersion.invokeExact();
    }
    /**
     * 读取当前已提交世界的 FNV-1a 校验值；宿主回调的内容由宿主另外校验。
     * @return 携带无符号 64 位校验值原始位的 long
     * @throws Throwable 世界已关闭、状态校验失败或原生调用失败
     */
    public long stateHash() throws Throwable {
        try (Arena output=Arena.ofConfined()) {
            MemorySegment low=output.allocate(JAVA_INT), high=output.allocate(JAVA_INT);
            check((int)stateHash.invokeExact(handle(),low,high));
            return Integer.toUnsignedLong(low.get(JAVA_INT,0)) |
                (Integer.toUnsignedLong(high.get(JAVA_INT,0)) << 32);
        }
    }
    /**
     * 释放世界和动态库；同步生命周期回调结束后才能关闭。
     * @throws IllegalStateException 回调中重入关闭或原生销毁调用失败；保留句柄供后续重试
     */
    @Override public void close() {
        if (world.equals(MemorySegment.NULL)) return;
        if (lifecycleCalls!=0) throw new IllegalStateException("Cannot close world during a lifecycle callback");
        try { destroy.invokeExact(world); }
        catch (Throwable error) { throw new IllegalStateException(error); }
        world=MemorySegment.NULL;
        arena.close();
    }
}
