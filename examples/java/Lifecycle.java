import java.lang.foreign.*;
import java.lang.invoke.MethodHandles;
import java.lang.invoke.MethodType;
import java.nio.file.Path;
import static java.lang.foreign.ValueLayout.*;

public final class Lifecycle {
    private static int keepCargo(RwWorld world, MemorySegment context, MemorySegment parent) {
        var calls=context.reinterpret(2*JAVA_INT.byteSize());
        calls.set(JAVA_INT,0,calls.get(JAVA_INT,0)+1);
        try {
            world.close();
            return -1;
        } catch (IllegalStateException expected) {
            calls.set(JAVA_INT,JAVA_INT.byteSize(),1);
        }
        return RwWorld.word(parent.reinterpret(RwWorld.OBJECT.byteSize()),RwWorld.ID)==6 ? 0:-1;
    }

    public static void main(String[] args) throws Throwable {
        try (var arena = Arena.ofConfined()) {
            var config = arena.allocateFrom(JAVA_INT,2,64,64,20,20,-1,0);
            try (var world = new RwWorld(Path.of(args[0]),config)) {
                var unit = arena.allocate(RwWorld.UNIT);
                RwWorld.putFloat(unit,RwWorld.Y_SCALE,1);
                RwWorld.putFloat(unit,RwWorld.RADIUS,1);
                RwWorld.putFloat(unit,RwWorld.MASS,1);
                RwWorld.putInt(unit,RwWorld.ID,1);
                RwWorld.putInt(unit,RwWorld.FLAGS,RwWorld.ORDERABLE|RwWorld.COLLIDABLE|RwWorld.ACTIVE|RwWorld.AUTO_TARGET);
                world.add(unit);
                var health = arena.allocate(RwCombat.HEALTH);
                health.set(JAVA_FLOAT,0,100); health.set(JAVA_FLOAT,4,100); health.set(JAVA_FLOAT,28,1);
                world.setHealth(1,health);
                world.enableLifecycle(1,RwWorld.KEEP_WRECK|RwWorld.CLEAR_COLLIDABLE,true);
                world.setTargetTimer(1,9);
                world.setAttackTimer(1,13);
                world.step(2);
                var targetTimer=arena.allocate(JAVA_FLOAT);
                world.getTargetTimer(1,targetTimer);
                if (targetTimer.get(JAVA_FLOAT,0)!=7) throw new AssertionError("Target timer must advance during a world step");
                var attackTimer=arena.allocate(JAVA_FLOAT);
                world.getAttackTimer(1,attackTimer);
                if (attackTimer.get(JAVA_FLOAT,0)!=11) throw new AssertionError("Attack timer must advance during a world step");
                var targets = arena.allocateFrom(JAVA_INT,1,1,2);
                var refs = arena.allocateFrom(JAVA_INT,1,1);
                world.setTargets(1,targets,refs);
                var result = arena.allocate(RwCombat.RESULT);
                var state = arena.allocate(RwWorld.OBJECT);
                var counts = arena.allocate(RwWorld.TEAM_UNIT_COUNTS);
                var id = arena.allocate(JAVA_INT);
                world.damage(1,101,MemorySegment.NULL,0,result);
                world.getObject(1,state);
                world.getTargets(1,targets,refs);
                System.out.printf("%d %d %d %d %d%n",targets.get(JAVA_INT,0),targets.get(JAVA_INT,4),
                    targets.get(JAVA_INT,8),refs.get(JAVA_INT,0),refs.get(JAVA_INT,4));
                world.objectIdAt(0,id);
                world.teamUnitCounts(0,counts);
                var life = state.asSlice(RwWorld.OBJECT_LIFECYCLE,RwWorld.LIFECYCLE.byteSize());
                System.out.printf("%d %d %d %d %d %d %d %d %d %d%n",world.count(),world.objectCount(),
                    id.get(JAVA_INT,0),life.get(JAVA_LONG,0),state.get(JAVA_INT,RwWorld.OBJECT_HEALTH+40),
                    life.get(JAVA_INT,12),life.get(JAVA_INT,16),life.get(JAVA_INT,20),
                    counts.get(JAVA_INT,0),result.get(JAVA_INT,4));
                var fall=arena.allocate(RwWorld.DEATH_FALL);
                fall.set(JAVA_FLOAT,4,.06f); fall.set(JAVA_INT,12,1);
                world.setDeathFall(1,fall); world.setHeight(1,.01f);
                world.step(1); world.step(0); world.step(0);
                world.getDeathFall(1,fall);
                if (fall.get(JAVA_INT,16)!=1 || fall.get(JAVA_INT,20)!=1 || fall.get(JAVA_FLOAT,0)!=0)
                    throw new AssertionError("Fall must cross zero, land and finish on separate updates");
                world.removeWreck(1);
                world.getObject(1,state);
                System.out.printf("%d %d %d%n",world.objectCount(),life.get(JAVA_INT,12),life.get(JAVA_INT,16));
                var cells = arena.allocate(RwWorld.TILE_COST,64*64);
                world.setCostLayer(RwWorld.MOVE_LAND,cells);
                RwWorld.putInt(unit,RwWorld.ID,2);
                RwWorld.putFloat(unit,RwWorld.X,110); RwWorld.putFloat(unit,RwWorld.Y,110);
                health.set(JAVA_FLOAT,28,.5f);
                var footprint = arena.allocate(RwWorld.FOOTPRINT);
                footprint.set(JAVA_INT,0,1);
                footprint.set(JAVA_FLOAT,4,10); footprint.set(JAVA_FLOAT,8,10);
                world.add(unit); world.setFootprint(2,footprint); world.setHealth(2,health);
                world.enableLifecycle(2,RwWorld.DEATH_BUILDING|RwWorld.KEEP_WRECK,true);
                world.rebuildBuildings(); world.getCostLayer(RwWorld.MOVE_LAND,cells);
                long cell = (5*64+5)*4L;
                if (cells.get(JAVA_BYTE,cell+1)!=-1) throw new AssertionError("Building must block");
                world.damage(2,100,MemorySegment.NULL,0,result); world.getObject(2,state);
                world.getCostLayer(RwWorld.MOVE_LAND,cells);
                if (state.get(JAVA_INT,RwWorld.OBJECT_HEALTH+40)!=1 || life.get(JAVA_INT,12)!=0 ||
                    cells.get(JAVA_BYTE,cell+1)!=0 || cells.get(JAVA_BYTE,cell+3)!=4)
                    throw new AssertionError("Unfinished building death must clear occupancy and remove object");
                health.set(JAVA_FLOAT,28,1);
                RwWorld.putInt(unit,RwWorld.ID,99);
                world.add(unit); world.setFootprint(99,footprint); world.setHealth(99,health);
                var income=arena.allocate(RwWorld.INCOME_STATE);
                RwWorld.putInt(income,0,RwWorld.INCOME_FABRICATOR_115);
                RwWorld.putInt(income,1,2);
                world.setIncome(99,income);
                world.enableLifecycle(99,RwWorld.DEATH_BUILDING|RwWorld.KEEP_WRECK,true);
                world.kill(99);
                var ground=arena.allocate(RwWorld.VEC2);
                var blast=arena.allocate(RwCombat.PROJECTILE_AREA);
                world.projectileGroundAt(0,ground);
                world.projectileAreaAt(0,blast,MemorySegment.NULL);
                if (ground.get(JAVA_FLOAT,0)!=110 || ground.get(JAVA_FLOAT,4)!=110 ||
                    blast.get(JAVA_FLOAT,0)!=450 || blast.get(JAVA_FLOAT,20)!=35)
                    throw new AssertionError("Fabricator explosion mismatch");
                world.removeWreck(99);
                world.step(35);
                if (world.projectileCount()!=0) throw new AssertionError("Explosion still active");
                world.collide(0,-1,0);
                for (int identity=3;identity<=4;++identity) {
                    RwWorld.putInt(unit,RwWorld.ID,identity);
                    world.add(unit); world.setHealth(identity,health);
                    world.enableLifecycle(identity,RwWorld.KEEP_WRECK|RwWorld.IGNORE_HEALTH,true);
                }
                world.configureAttachments(3,arena.allocateFrom(JAVA_INT,0),true);
                var transforms=arena.allocate(RwWorld.ATTACHMENT_TRANSFORM);
                transforms.set(JAVA_FLOAT,8,10);
                world.setAttachmentTransforms(3,transforms); world.setHeight(3,5);
                world.setAttachmentTargets(3,arena.allocateFrom(JAVA_INT,RwWorld.ONLY_PARENT_TARGET));
                world.setAttachmentCargo(3,arena.allocateFrom(JAVA_INT,1));
                world.setAttachmentBuild(3, arena.allocateFrom(JAVA_INT, 1));
                world.setAttachmentKeepTeam(3, arena.allocateFrom(JAVA_INT, 1));
                world.setAttachmentUnloadPosition(3, arena.allocateFrom(JAVA_INT, 1));
                world.setTargetTimer(4,9);
                world.attach(3,4,0);
                world.setTransportParent(3,0); world.setTransportParent(4,3);
                world.updateAttachments(3);
                var carrier=arena.allocate(JAVA_INT); world.getTransportParent(4,carrier);
                if (carrier.get(JAVA_INT,0)!=3) throw new AssertionError("Keep direct parent transport");
                world.setTransportParent(4,0);
                var height=arena.allocate(JAVA_FLOAT); world.getHeight(4,height);
                world.getObject(4,state);
                if (height.get(JAVA_FLOAT,0)!=15 || RwWorld.word(state,RwWorld.X)!=RwWorld.word(unit,RwWorld.X) ||
                    RwWorld.word(state,RwWorld.Y)!=RwWorld.word(unit,RwWorld.Y))
                    throw new AssertionError("Attachment transform must update position and height");
                world.getTargetTimer(4,height);
                if (height.get(JAVA_FLOAT,0)!=5) throw new AssertionError("Parent target rule must reset timer");
                var attachment=arena.allocate(RwWorld.ATTACHMENT);
                var slots=arena.allocate(RwWorld.ATTACHMENT_SLOT);
                world.getAttachments(4,attachment,MemorySegment.NULL);
                if (attachment.get(JAVA_INT,0)!=3 || attachment.get(JAVA_INT,8)!=-1)
                    throw new AssertionError("Attachment parent and timestamp");
                world.detach(4);
                var cargo=arena.allocateFrom(JAVA_INT,4); var cargoCount=arena.allocate(JAVA_INT);
                world.setBuildProgress(3, .5f);
                world.setPaidBuildProgress(4, .25f);
                world.attachCreated(3, cargo);
                var paid = arena.allocate(JAVA_FLOAT);
                world.getPaidBuildProgress(4, paid);
                world.getObject(4, state);
                if (paid.get(JAVA_FLOAT, 0) != .5f || state.get(JAVA_FLOAT, RwWorld.OBJECT_HEALTH + 28) != .5f) {
                    throw new AssertionError("Created child must inherit both build values");
                }
                world.setBuildProgress(3, 1);
                world.detach(4);
                world.setTransportRules(3,arena.allocateFrom(JAVA_INT,2,1,RwWorld.TRANSPORT_NEUTRAL_WHEN_EMPTY,0,0,0),MemorySegment.NULL);
                world.loadCargoUnchecked(3,4);
                world.removeCargo(3,4);
                world.getObject(3,state);
                if (RwWorld.word(state,RwWorld.TEAM)!=-1) throw new AssertionError("Expected neutral carrier");
                world.getCargo(3,cargoCount,cargo);
                if (cargoCount.get(JAVA_INT,0)!=0) throw new AssertionError("Cargo must be empty after removal");
                var tags=arena.allocateFrom(JAVA_INT,71);
                var rules=arena.allocateFrom(JAVA_INT,2,1,RwWorld.TRANSPORT_ALLOW_NEUTRAL|RwWorld.TRANSPORT_ADOPT_TEAM,
                                             1<<RwWorld.MOVE_WATER,0,1);
                try {
                    world.setTransportRules(3,rules,MemorySegment.NULL);
                    throw new AssertionError("Missing tags accepted");
                } catch (IllegalArgumentException expected) {
                    // FFM 必须在进入 C 之前拒绝过短缓冲区。
                }
                world.setTransportRules(3,rules,tags);
                world.setTransportRules(4,arena.allocateFrom(JAVA_INT,0,2,0,0,1,0),tags);
                var loaded=arena.allocate(JAVA_INT);
                world.canLoadCargo(3,4,false,loaded);
                if (loaded.get(JAVA_INT,0)!=0) throw new AssertionError("Land cargo accepted");
                var terrain=arena.allocate(RwWorld.TERRAIN_STATE);
                world.getTerrainState(4,terrain);
                RwWorld.putInt(terrain,0,RwWorld.MOVE_WATER);
                world.setTerrainState(4,terrain);
                world.canLoadCargo(3,4,false,loaded);
                if (loaded.get(JAVA_INT,0)!=1) throw new AssertionError("Expected eligible cargo");
                world.tryLoadCargo(3,4,false,loaded);
                if (loaded.get(JAVA_INT,0)!=1) throw new AssertionError("Expected successful load");
                world.getObject(3,state);
                if (RwWorld.word(state,RwWorld.TEAM)!=RwWorld.word(unit,RwWorld.TEAM))
                    throw new AssertionError("Expected passenger team");
                world.cargoSlotsUsed(3,cargoCount);
                if (cargoCount.get(JAVA_INT,0)!=2) throw new AssertionError("Expected two slots");
                world.tryLoadCargo(3,4,false,loaded);
                if (loaded.get(JAVA_INT,0)!=0) throw new AssertionError("Duplicate load accepted");
                RwWorld.putInt(terrain,0,RwWorld.MOVE_LAND);
                world.setTerrainState(4,terrain);
                world.updateAttachments(3);
                world.getPaidBuildProgress(4, paid);
                if (paid.get(JAVA_FLOAT, 0) != 1) {
                    throw new AssertionError("Cargo attachment must finish construction");
                }
                world.getCargo(3,cargoCount,cargo); world.getTransportParent(4,carrier);
                if (cargoCount.get(JAVA_INT,0)!=1 || cargo.get(JAVA_INT,0)!=4 || carrier.get(JAVA_INT,0)!=0)
                    throw new AssertionError("Cargo attachment must keep membership and clear transport");
                var unload=arena.allocate(RwWorld.UNLOAD_RULES);
                unload.set(JAVA_FLOAT,8,180);
                world.setUnloadRules(3,unload);
                world.unloadCargo(3,4,true,false,loaded);
                var exclusion=arena.allocate(RwWorld.UNLOAD_STATE);
                world.getUnloadState(4,exclusion);
                if (loaded.get(JAVA_INT,0)!=1 || exclusion.get(JAVA_INT,0)!=3 || exclusion.get(JAVA_FLOAT,4)!=85)
                    throw new AssertionError("Expected in-place unload");
                world.unloadLastCargo(3,true,loaded);
                if (loaded.get(JAVA_INT,0)!=0) throw new AssertionError("Expected empty cargo");
                world.loadCargoUnchecked(3,4); world.updateAttachments(3);
                world.clearCargo(3,true); world.checkDeath(4); world.getCargo(3,cargoCount,cargo); world.getObject(4,state);
                if (cargoCount.get(JAVA_INT,0)!=0 || state.get(JAVA_FLOAT,RwWorld.OBJECT_HEALTH)!=-1 ||
                    state.get(JAVA_INT,RwWorld.OBJECT_HEALTH+40)!=0 || life.get(JAVA_INT,8)!=1)
                    throw new AssertionError("Cargo clear must defer passenger death");
                world.kill(3);
                world.getAttachments(3,attachment,slots); world.getObject(4,state);
                if (attachment.get(JAVA_INT,16)!=1 || slots.get(JAVA_INT,0)!=0 ||
                    state.get(JAVA_INT,RwWorld.OBJECT_HEALTH+40)!=1 || life.get(JAVA_INT,16)!=1 ||
                    (RwWorld.word(state,RwWorld.FLAGS)&RwWorld.COLLIDABLE)==0)
                    throw new AssertionError("Parent death must force-remove attached child");
                RwWorld.putInt(unit,RwWorld.ID,5); world.add(unit); world.setHealth(5,health);
                world.enableLifecycle(5,RwWorld.KEEP_WRECK,true);
                var events=arena.allocate(RwWorld.EVENT_STATE);
                events.set(JAVA_INT,0,1); events.set(JAVA_FLOAT,4,1); events.set(JAVA_INT,8,1);
                var listeners=arena.allocate(RwWorld.EVENT_LISTENER);
                listeners.set(JAVA_INT,0,RwWorld.NEW_MESSAGE); listeners.set(JAVA_INT,4,RwWorld.ADD_ENERGY);
                listeners.set(JAVA_INT,8,1); listeners.set(JAVA_INT,12,RwWorld.MESSAGE_SELF);
                listeners.set(JAVA_FLOAT,16,2);
                world.setEvents(5,events,listeners); world.emitEvent(5,RwWorld.NEW_MESSAGE,3);
                if (world.eventCount()!=1) throw new AssertionError("Message must be queued");
                var queued=arena.allocate(RwWorld.QUEUED_EVENT);
                world.eventAt(0,queued);
                if (queued.get(JAVA_INT,0)!=5 || queued.get(JAVA_INT,4)!=3 || queued.get(JAVA_INT,12)!=0)
                    throw new AssertionError("Queued receiver, source and listener");
                world.processEvents(); world.getEvents(5,events,listeners);
                if (events.get(JAVA_FLOAT,4)!=5 || world.eventCount()!=0)
                    throw new AssertionError("Recursive message must stop after the listener limit");
                world.removeObject(5); world.getObject(5,state);
                if (state.get(JAVA_INT,RwWorld.OBJECT_HEALTH+40)!=0 ||
                    state.get(JAVA_FLOAT,RwWorld.OBJECT_HEALTH)!=100 || life.get(JAVA_INT,16)!=1)
                    throw new AssertionError("Direct removal must preserve health");
                for (int identity=6;identity<=7;++identity) {
                    RwWorld.putInt(unit,RwWorld.ID,identity);
                    world.add(unit); world.setHealth(identity,health);
                    world.enableLifecycle(identity,RwWorld.KEEP_WRECK|RwWorld.CLEAR_CARGO|RwWorld.KILL_CARGO,true);
                }
                var calls=arena.allocateFrom(JAVA_INT,0,0);
                var callbackMethod=MethodHandles.lookup().findStatic(Lifecycle.class,"keepCargo",
                    MethodType.methodType(int.class,RwWorld.class,MemorySegment.class,MemorySegment.class)).bindTo(world);
                // arena 的寿命覆盖同步 upcall；清除借用引用后才释放 stub 和 context。
                var callback=Linker.nativeLinker().upcallStub(callbackMethod,
                    FunctionDescriptor.of(JAVA_INT,ADDRESS,ADDRESS),arena);
                world.setCargoCondition(6,callback,calls);
                world.setCargo(6,arena.allocateFrom(JAVA_INT,7));
                world.kill(6); world.getObject(7,state);
                if (calls.get(JAVA_INT,0)!=1 || calls.get(JAVA_INT,JAVA_INT.byteSize())!=1 ||
                    state.get(JAVA_FLOAT,RwWorld.OBJECT_HEALTH)!=100)
                    throw new AssertionError("Dynamic condition must keep cargo despite static KILL");
                world.setCargoCondition(6,null,null);

                var targetConfig=arena.allocateFrom(JAVA_INT,8,64,64,20,20,0,0);
                try (var targetWorld=new RwWorld(Path.of(args[0]),targetConfig)) {
                    var targetUnit=arena.allocate(RwWorld.UNIT);
                    RwWorld.putFloat(targetUnit,RwWorld.Y_SCALE,1);
                    RwWorld.putFloat(targetUnit,RwWorld.RADIUS,1);
                    RwWorld.putFloat(targetUnit,RwWorld.MASS,1);
                    var targetHealth=arena.allocate(RwCombat.HEALTH);
                    targetHealth.set(JAVA_FLOAT,0,100);
                    targetHealth.set(JAVA_FLOAT,4,100);
                    targetHealth.set(JAVA_FLOAT,28,1);
                    for (int identity=1;identity<=8;++identity) {
                        RwWorld.putInt(targetUnit,RwWorld.ID,identity);
                        RwWorld.putInt(targetUnit,RwWorld.TEAM,identity==4 ? 4:identity==8 ? 2:0);
                        RwWorld.putFloat(targetUnit,RwWorld.X,identity==4 ? 80:identity==8 ? 120:100);
                        int flags=RwWorld.MOBILE|RwWorld.ORDERABLE|RwWorld.COLLIDABLE|RwWorld.ACTIVE;
                        if (identity==3 || identity==5 || identity==7) flags|=RwWorld.AUTO_TARGET;
                        RwWorld.putInt(targetUnit,RwWorld.FLAGS,flags);
                        targetWorld.add(targetUnit);
                        targetWorld.setHealth(identity,targetHealth);
                        targetWorld.enableLifecycle(identity,RwWorld.KEEP_WRECK,true);
                    }
                    targetWorld.configureAttachments(2,arena.allocateFrom(JAVA_INT,0),true);
                    targetWorld.setAttachmentTargets(2,arena.allocateFrom(JAVA_INT,RwWorld.INHERIT_TARGET_IF_EMPTY));
                    var targetSnapshot=arena.allocateFrom(JAVA_INT,1,0,0);
                    targetWorld.setTargets(2,targetSnapshot,MemorySegment.NULL);
                    targetWorld.attach(2,3,0);
                    targetSnapshot.set(JAVA_INT,0,4);
                    targetWorld.setTargets(5,targetSnapshot,MemorySegment.NULL);
                    targetSnapshot.set(JAVA_INT,0,1);
                    targetWorld.setTargets(6,targetSnapshot,MemorySegment.NULL);
                    var turretTargets=arena.allocateFrom(JAVA_INT,1,1,1);
                    var turretReference=arena.allocateFrom(JAVA_INT,1);
                    targetWorld.setTargets(7,turretTargets,turretReference);
                    targetWorld.step(1);
                    targetWorld.getTargets(3,targetSnapshot,MemorySegment.NULL);
                    if (targetSnapshot.get(JAVA_INT,0)!=1) throw new AssertionError("Attached child must retain its parent's target");
                    targetWorld.getTargets(5,targetSnapshot,MemorySegment.NULL);
                    if (targetSnapshot.get(JAVA_INT,0)!=4) throw new AssertionError("Enemy target must remain cached");
                    targetWorld.getTargets(6,targetSnapshot,MemorySegment.NULL);
                    if (targetSnapshot.get(JAVA_INT,0)!=1) throw new AssertionError("Ineligible unit must keep its target");
                    targetWorld.getTargets(7,turretTargets,turretReference);
                    if (turretTargets.get(JAVA_INT,0)!=0 || turretReference.get(JAVA_INT,0)!=1)
                        throw new AssertionError("Primary target cleanup must preserve turret references");

                    var profile=arena.allocate(RwCombat.TARGET_PROFILE);
                    RwWorld.putInt(profile,1,1);
                    targetWorld.setTargetProfile(4,profile);
                    targetWorld.setTargetProfile(8,profile);
                    RwWorld.putInt(profile,0,1);
                    RwWorld.putInt(profile,3,RwCombat.TARGET_ATTACK_ENABLED|RwCombat.TARGET_SEARCH_ENABLED|
                        RwCombat.TARGET_RANGE_LIMITED);
                    RwWorld.putFloat(profile,4,100);
                    targetWorld.setTargetProfile(7,profile.asReadOnly());
                    var turret=arena.allocate(RwCombat.TURRET_STATE);
                    RwWorld.putFloat(turret,0,30);
                    RwWorld.putFloat(turret,2,5);
                    targetWorld.setTurrets(7,turret);
                    var runtime=arena.allocate(RwCombat.TURRET_RUNTIME);
                    RwWorld.putFloat(runtime,2,10);
                    RwWorld.putFloat(runtime,6,5);
                    RwWorld.putInt(runtime,11,-1);
                    targetWorld.setTurretRuntime(7,runtime.asReadOnly());
                    try {
                        targetWorld.setTurretRuntime(7,runtime.asSlice(0,1));
                        throw new AssertionError("Partial runtime accepted");
                    } catch (IllegalArgumentException expected) {
                        // 无效缓冲不能覆盖刚装入的完整槽位。
                    }
                    targetWorld.step(0);
                    targetWorld.getTargets(7,turretTargets,turretReference);
                    targetWorld.getAttackTimer(7,attackTimer);
                    if (RwWorld.word(turretTargets,0)!=8 || attackTimer.get(JAVA_FLOAT,0)!=20)
                        throw new AssertionError("Equal-distance selection and attack timer mismatch");
                    if (RwWorld.word(turretReference,0)!=8) throw new AssertionError("Turret target mismatch");
                    targetWorld.step(1);
                    var turretCount=arena.allocate(JAVA_INT);
                    targetWorld.getTurrets(7,turret,turretCount);
                    targetWorld.getTurretRuntime(7,runtime,turretCount);
                    if (RwWorld.word(turretCount,0)!=1 || turret.get(JAVA_FLOAT,0)!=25 ||
                        runtime.get(JAVA_FLOAT,4)!=70 || runtime.get(JAVA_FLOAT,8)!=9)
                        throw new AssertionError("Turret timing or turn mismatch");
                    var seed=arena.allocate(JAVA_INT);
                    targetWorld.setRandomSeed(-115);
                    targetWorld.getRandomSeed(seed);
                    if (RwWorld.word(seed,0)!=-115) throw new AssertionError("Random seed mismatch");
                    var stats=arena.allocate(RwCombat.COMBAT_STATS);
                    RwWorld.putInt(stats,0,7);
                    targetWorld.setCombatStats(7,stats.asReadOnly());
                    var weapon=arena.allocate(RwCombat.WEAPON_STATE);
                    RwWorld.putFloat(weapon,6,5);
                    RwWorld.putFloat(weapon,7,20);
                    RwWorld.putFloat(weapon,8,25);
                    RwWorld.putInt(weapon,9,RwCombat.WEAPON_ENABLED);
                    targetWorld.setWeapons(7,weapon.asReadOnly());
                    try {
                        targetWorld.setWeapons(7,weapon.asSlice(0,1));
                        throw new AssertionError("Partial weapon accepted");
                    } catch (IllegalArgumentException expected) {
                        // 短缓冲区不得被截成零槽卸载。
                    }
                    targetWorld.step(9);
                    if (targetWorld.projectileCount()!=0) throw new AssertionError("Shot during reload");
                    targetWorld.step(1);
                    var shot=arena.allocate(RwCombat.PROJECTILE_STATE);
                    targetWorld.projectileAt(0,shot);
                    targetWorld.getWeapons(7,weapon,turretCount);
                    if (targetWorld.projectileCount()!=1 || RwWorld.word(shot,0)!=7 || RwWorld.word(shot,1)!=8 ||
                        shot.get(JAVA_FLOAT,44)!=1 || shot.get(JAVA_FLOAT,40)!=19 || RwWorld.word(turretCount,0)!=1 ||
                        (RwWorld.word(weapon,9)&RwCombat.WEAPON_ALTERNATE)==0) throw new AssertionError("Shot mismatch");
                    targetWorld.setWeapons(7,MemorySegment.NULL);
                    targetWorld.step(4);
                    targetWorld.getHealth(8,targetHealth);
                    targetWorld.getCombatStats(7,stats);
                    if (targetWorld.projectileCount()!=0 || targetHealth.get(JAVA_FLOAT,0)!=75 ||
                        RwWorld.word(stats,0)!=7 || stats.get(JAVA_FLOAT,4)!=25) throw new AssertionError("Damage mismatch");
                    var ammo=arena.allocate(RwCombat.WEAPON_AMMO);
                    RwWorld.putInt(ammo,0,1);
                    RwWorld.putInt(ammo,1,RwCombat.AMMO_ENABLED);
                    RwWorld.putFloat(ammo,2,3);
                    RwWorld.putFloat(ammo,3,60);
                    RwWorld.putFloat(ammo,4,15);
                    RwWorld.putFloat(ammo,5,10);
                    RwWorld.putFloat(ammo,6,1);
                    RwWorld.putFloat(ammo,8,4);
                    RwWorld.putFloat(ammo,9,2);
                    RwWorld.putInt(ammo,12,RwCombat.FLIGHT_BALLISTIC);
                    targetWorld.setWeapons(7,weapon);
                    targetWorld.setAmmo(7,ammo.asReadOnly());
                    targetWorld.getAmmo(7,ammo,turretCount);
                    if (RwWorld.word(turretCount,0)!=1) throw new AssertionError("Ammo count mismatch");
                    var area=arena.allocate(RwCombat.WEAPON_AREA);
                    RwWorld.putFloat(area,0,10);
                    RwWorld.putFloat(area,1,30);
                    RwWorld.putFloat(area,3,5);
                    RwWorld.putInt(area,4,RwCombat.AREA_NO_FALLOFF);
                    targetWorld.setWeaponArea(7,area.asReadOnly());
                    try {
                        targetWorld.setWeaponArea(7,area.asSlice(0,1));
                        throw new AssertionError("Partial area accepted");
                    } catch (IllegalArgumentException expected) {
                        // 截断的结构不能清空先前装入的范围效果。
                    }
                    targetWorld.getWeaponArea(7,area,turretCount);
                    if (RwWorld.word(turretCount,0)!=1) throw new AssertionError("Area count mismatch");
                    targetWorld.step(1);
                    targetWorld.setWeapons(7,MemorySegment.NULL);
                    targetWorld.step(1);
                    var flight=arena.allocate(RwCombat.PROJECTILE_FLIGHT);
                    targetWorld.projectileFlightAt(0,flight);
                    targetWorld.projectileAt(0,shot);
                    if ((RwWorld.word(flight,7)&RwCombat.FLIGHT_AT_PEAK)==0 || shot.get(JAVA_FLOAT,36)!=4 ||
                        shot.get(JAVA_FLOAT,20)!=4 || shot.get(JAVA_FLOAT,48)!=15) throw new AssertionError("Flight mismatch");
                    var wave=arena.allocate(RwCombat.PROJECTILE_AREA);
                    var hitId=arena.allocate(JAVA_INT);
                    for (int i=0;i<10;i++) {
                        targetWorld.step(1);
                        targetWorld.projectileAreaAt(0,wave,hitId);
                        if (RwWorld.word(wave,10)>0) break;
                    }
                    targetWorld.getHealth(8,targetHealth);
                    if (wave.get(JAVA_FLOAT,0)!=10 || RwWorld.word(wave,6)!=1 || RwWorld.word(wave,10)!=1 ||
                        RwWorld.word(hitId,0)!=8 || targetHealth.get(JAVA_FLOAT,0)!=50)
                        throw new AssertionError("Area hit mismatch");
                    profile.fill((byte)0);
                    targetWorld.getTargetProfile(7,profile);
                    if (profile.get(JAVA_FLOAT,16)!=100) throw new AssertionError("Target profile round trip failed");
                    RwWorld.putFloat(profile,4,10);
                    targetWorld.setTargetProfile(7,profile);
                    targetWorld.step(20);
                    targetWorld.getTargets(7,turretTargets,turretReference);
                    if (RwWorld.word(turretTargets,0)!=0) throw new AssertionError("Out-of-range target retained");
                }
            }
        }
    }
}
