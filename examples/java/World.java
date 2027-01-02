import java.lang.foreign.*;
import java.nio.file.Path;
import static java.lang.foreign.ValueLayout.*;

public final class World {
    public static void main(String[] args) throws Throwable {
        try (var arena=Arena.ofConfined()) {
            var config=arena.allocate(RwWorld.CONFIG);
            int[] values={8,128,128,20,20,0,0};
            for (int i=0;i<values.length;++i) RwWorld.putInt(config,i,values[i]);
            try (var world=new RwWorld(Path.of(args[0]),config)) {
                for (int id=1;id<=2;++id) {
                    var unit=arena.allocate(RwWorld.UNIT);
                    RwWorld.putInt(unit,RwWorld.ID,id);
                    RwWorld.putInt(unit,RwWorld.FLAGS,RwWorld.MOBILE|RwWorld.ORDERABLE|RwWorld.CAN_MOVE|RwWorld.COLLIDABLE|RwWorld.ACTIVE);
                    RwWorld.putFloat(unit,RwWorld.X,(id-1)*12);
                    RwWorld.putFloat(unit,RwWorld.RADIUS,10); RwWorld.putFloat(unit,RwWorld.MASS,3000);
                    RwWorld.putFloat(unit,RwWorld.SPEED,2); RwWorld.putFloat(unit,RwWorld.Y_SCALE,1);
                    RwWorld.putFloat(unit,RwWorld.THROTTLE,1); RwWorld.putFloat(unit,RwWorld.HEADING,45);
                    RwWorld.putFloat(unit,RwWorld.ACCELERATION,0.1f);
                    RwWorld.putFloat(unit,RwWorld.DECELERATION,0.25f);
                    RwWorld.putFloat(unit,RwWorld.TURN_SPEED,6);
                    world.add(unit);
                }
                var turrets=arena.allocate(RwCombat.TURRET_STATE);
                turrets.set(JAVA_FLOAT,0,35f);
                turrets.set(JAVA_FLOAT,4,-2f);
                turrets.set(JAVA_FLOAT,8,3f);
                turrets.set(JAVA_FLOAT,12,0.25f);
                turrets.set(JAVA_FLOAT,16,0.5f);
                turrets.set(JAVA_FLOAT,20,4f);
                turrets.set(JAVA_FLOAT,24,-6f);
                world.setTurrets(1,turrets.asReadOnly());
                boolean rejectedPartialState=false;
                try {
                    world.setTurrets(1,arena.allocate(1));
                } catch (IllegalArgumentException expected) {
                    rejectedPartialState=true;
                }
                if (!rejectedPartialState)
                    throw new IllegalStateException("Partial turret state was accepted");
                var actualTurrets=arena.allocate(RwCombat.TURRET_STATE);
                var turretCount=arena.allocate(JAVA_INT);
                world.getTurrets(1,actualTurrets,turretCount);
                if (turretCount.get(JAVA_INT,0)!=1 || actualTurrets.get(JAVA_FLOAT,0)!=35f ||
                    actualTurrets.get(JAVA_FLOAT,20)!=4f || actualTurrets.get(JAVA_FLOAT,24)!=-6f)
                    throw new IllegalStateException("Turret state round trip failed");
                world.setTurrets(1,MemorySegment.NULL);
                world.getTurrets(1,MemorySegment.NULL,turretCount);
                if (turretCount.get(JAVA_INT,0)!=0)
                    throw new IllegalStateException("Turret state clear failed");
                var mine=arena.allocate(RwWorld.UNIT);
                RwWorld.putInt(mine,RwWorld.ID,3);
                RwWorld.putInt(mine,RwWorld.FLAGS,RwWorld.ORDERABLE|RwWorld.ACTIVE);
                RwWorld.putFloat(mine,RwWorld.X,1900);
                RwWorld.putFloat(mine,RwWorld.RADIUS,10);
                RwWorld.putFloat(mine,RwWorld.MASS,3000);
                RwWorld.putFloat(mine,RwWorld.Y_SCALE,1);
                world.add(mine);
                var health = arena.allocate(RwCombat.HEALTH);
                RwWorld.putFloat(health, 0, 900);
                RwWorld.putFloat(health, 1, 1000);
                RwWorld.putFloat(health, 7, 1);
                world.setHealth(3, health);
                var economy=arena.allocate(RwWorld.TEAM_ECONOMY);
                economy.set(JAVA_DOUBLE,0,3500.125);
                var income=arena.allocate(RwWorld.INCOME_STATE);
                RwWorld.putInt(income,0,RwWorld.INCOME_EXTRACTOR);
                RwWorld.putInt(income,1,2);
                world.setTeamEconomy(0,economy.asReadOnly());
                world.setIncomeMultiplier(1.5f);
                world.setIncome(3,income);
                var accepted = arena.allocate(JAVA_INT);
                var upgrade = arena.allocate(RwWorld.UPGRADE_STATE);
                world.tryUpgrade(3, 3, false, accepted);
                for (int i=0;i<120;++i) world.step(1f);
                world.getUpgrade(3, upgrade);
                float progress = upgrade.get(JAVA_FLOAT, 4);
                if (accepted.get(JAVA_INT, 0) != 1 || RwWorld.word(upgrade, 0) != 3 ||
                    !(progress > 0 && progress < 1) || progress != upgrade.get(JAVA_FLOAT, 8)) {
                    throw new AssertionError("Upgrade did not start");
                }
                var paid=arena.allocate(JAVA_INT);
                var multiplier=arena.allocate(JAVA_FLOAT);
                world.addCredits(0,1);
                world.trySpendCredits(0,1.25,paid);
                world.getTeamEconomy(0,economy);
                world.getIncomeMultiplier(multiplier);
                world.getIncome(3,income);
                if (paid.get(JAVA_INT,0)!=1 || economy.get(JAVA_DOUBLE,0)!=1053.875 || RwWorld.word(economy,4)!=120 ||
                    multiplier.get(JAVA_FLOAT,0)!=1.5f || income.get(JAVA_FLOAT,8)!=0)
                    throw new AssertionError("Income or payment mismatch");
                world.tryUpgrade(3, 3, true, accepted);
                world.getTeamEconomy(0, economy);
                if (accepted.get(JAVA_INT, 0) != 1 || economy.get(JAVA_DOUBLE, 0) != 3553.875) {
                    throw new AssertionError("Upgrade refund mismatch");
                }
                var time=arena.allocate(JAVA_INT); var tick=arena.allocate(JAVA_INT);
                world.clock(time,tick);
                System.out.printf("%08x %08x",time.get(JAVA_INT,0),tick.get(JAVA_INT,0));
                for (int id=1;id<=2;++id) {
                    var unit=arena.allocate(RwWorld.UNIT); var collision=arena.allocate(RwWorld.COLLISION);
                    world.get(id,unit,collision);
                    for (int offset:new int[]{RwWorld.X,RwWorld.Y,RwWorld.PUSH_X,RwWorld.PUSH_Y,RwWorld.LAST_CONTACT,RwWorld.NEXT_QUERY_MS})
                        System.out.printf(" %08x",RwWorld.word(unit,offset));
                    System.out.printf(" %08x",RwWorld.word(collision,0));
                }
                System.out.println();
                System.out.printf("hash %d %016x%n",world.stateHashVersion(),world.stateHash());
                if (args.length>1 && args[1].equals("--route")) {
                    var cells=arena.allocate(RwWorld.TILE_COST,128*128);
                    cells.set(JAVA_BYTE,(9*128+8)*4L,(byte)-1);
                    world.setCostLayer(RwWorld.MOVE_LAND,cells);
                    var target=arena.allocate(RwWorld.VEC2);
                    RwWorld.putFloat(target,0,226.25f); RwWorld.putFloat(target,1,168.75f);
                    var options=arena.allocate(RwWorld.PATH_OPTIONS);
                    RwWorld.putInt(options,4,RwWorld.PATH_LOCKSTEP);
                    world.planUnitPath(1,target,options);
                    for (int i=0;i<14;++i) world.step(1f);
                    var state=arena.allocate(RwWorld.PATH_STATE);
                    var points=arena.allocate(RwWorld.VEC2,RwWorld.UNIT_PATH_CAPACITY);
                    world.getUnitPath(1,state,points);
                    int count=RwWorld.word(state,4);
                    System.out.printf("%08x %08x %08x",RwWorld.word(state,2),RwWorld.word(state,3),count);
                    for (int i=0;i<2*count;++i) System.out.printf(" %08x",RwWorld.word(points,i));
                    System.out.println();
                    var driver=arena.allocate(RwWorld.ROUTE_DRIVER);
                    RwWorld.putFloat(driver,1,1f);
                    world.setRouteDriver(1,driver);
                    for (int i=0;i<120;++i) world.step(1f);
                    var unit=arena.allocate(RwWorld.UNIT);
                    world.get(1,unit,arena.allocate(RwWorld.COLLISION));
                    world.getUnitPath(1,state,points);
                    System.out.printf("%08x %08x %08x%n",RwWorld.word(unit,RwWorld.X),RwWorld.word(unit,RwWorld.Y),RwWorld.word(state,4));
                    var move=arena.allocate(RwWorld.MOVE_ORDER);
                    RwWorld.putInt(move,2,RwWorld.PATH_LOCKSTEP);
                    for (float[] xy:new float[][]{{180,210},{120,200}}) {
                        RwWorld.putFloat(move,0,xy[0]); RwWorld.putFloat(move,1,xy[1]);
                        world.queueMove(1,move);
                    }
                    for (int i=0;i<240;++i) world.step(1f);
                    var status=arena.allocate(RwWorld.MOVE_STATUS);
                    world.getMove(1,status);
                    world.get(1,unit,arena.allocate(RwWorld.COLLISION));
                    System.out.printf("%08x %08x %08x%n",RwWorld.word(unit,RwWorld.X),RwWorld.word(unit,RwWorld.Y),RwWorld.word(status,2));
                }
            }
            try (var world = new RwWorld(Path.of(args[0]), config)) {
                var center = arena.allocate(RwWorld.UNIT);
                RwWorld.putInt(center, RwWorld.ID, 1);
                RwWorld.putInt(center, RwWorld.FLAGS, RwWorld.ORDERABLE | RwWorld.ACTIVE);
                RwWorld.putFloat(center, RwWorld.RADIUS, 30);
                RwWorld.putFloat(center, RwWorld.MASS, 3000);
                RwWorld.putFloat(center, RwWorld.X, 200);
                RwWorld.putFloat(center, RwWorld.Y, 200);
                RwWorld.putFloat(center, RwWorld.Y_SCALE, 1);
                world.add(center);
                var health = arena.allocate(RwCombat.HEALTH);
                RwWorld.putFloat(health, 0, 4000);
                RwWorld.putFloat(health, 1, 4000);
                RwWorld.putFloat(health, 7, 1);
                world.setHealth(1, health);
                world.setIncome(1, arena.allocateFrom(JAVA_INT, RwWorld.INCOME_COMMAND_CENTER, 1, 0));
                var economy = arena.allocate(RwWorld.TEAM_ECONOMY);
                economy.set(JAVA_DOUBLE, 0, 500);
                world.setTeamEconomy(0, economy);
                world.setTeamUnitLimit(0, 1);
                world.setRally(1, arena.allocateFrom(JAVA_FLOAT, 300f, 420f));
                var accepted = arena.allocate(JAVA_INT);
                world.tryProduceBuilder(1, false, accepted);
                world.step(499);
                var factory = arena.allocate(RwWorld.FACTORY_STATE);
                var population = arena.allocate(RwWorld.TEAM_POPULATION);
                world.getFactory(1, factory);
                world.getTeamPopulation(0, population);
                if (RwWorld.word(accepted, 0) != 1 || RwWorld.word(factory, 0) != 1 ||
                    RwWorld.word(population, 1) != 1 || RwWorld.word(population, 2) != 1) {
                    throw new AssertionError("Builder order mismatch");
                }
                world.step(1);
                var producer = arena.allocate(JAVA_INT);
                var move = arena.allocate(RwWorld.MOVE_ORDER);
                world.getProducerId(2, producer);
                world.getQueuedMove(2, 1, move);
                if (RwWorld.word(producer, 0) != 1 || move.get(JAVA_FLOAT, 0) != 301 || move.get(JAVA_FLOAT, 4) != 420) {
                    throw new AssertionError("Builder exit order mismatch");
                }
                RwWorld.putFloat(health, 0, 3999);
                RwWorld.putFloat(health, 7, .99975f);
                world.setHealth(1, health);
                world.setPaidBuildProgress(1, .99975f);
                world.setBuildCost(1, 1200);
                world.commandRepair(2, 1, false);
                for (int i = 0; i < 80; i++) {
                    world.step(1);
                }
                var builder = arena.allocate(RwWorld.BUILDER_STATE);
                var resources = arena.allocate(RwWorld.TEAM_BUILD_STATE);
                var target = arena.allocate(JAVA_INT);
                var cost = arena.allocate(JAVA_INT);
                world.getBuilder(2, builder);
                world.getTeamBuildState(0, resources);
                world.getBuildCost(1, cost);
                world.getQueuedRepairTarget(2, 0, target);
                world.getHealth(1, health);
                float repaired = health.get(JAVA_FLOAT, 0);
                if (target.get(JAVA_INT, 0) != 1 || cost.get(JAVA_INT, 0) != 1200 || builder.get(JAVA_FLOAT, 0) != 30 ||
                    resources.get(JAVA_FLOAT, 0) != 81 || health.getAtIndex(JAVA_FLOAT, 7) != 1 ||
                    !(repaired > 3999 && repaired < 4000)) {
                    throw new AssertionError("Builder repair mismatch");
                }
                var tiles = arena.allocate(RwWorld.MAP_TILE, (long)values[1] * values[2]);
                long item = (10L * values[2] + 7) * RwWorld.MAP_TILE.byteSize() + 2;
                tiles.set(JAVA_BYTE, item, (byte)(RwWorld.TILE_PRESENT | RwWorld.TILE_RESOURCE));
                world.setMapTiles(tiles);
                world.addCredits(0, 700);
                world.commandBuild(2, RwWorld.INCOME_EXTRACTOR_115, arena.allocateFrom(JAVA_FLOAT, 210f, 150f), false);
                var kind = arena.allocate(JAVA_INT);
                var failure = arena.allocate(JAVA_INT);
                world.getQueuedBuildKind(2, 0, kind);
                world.step(1);
                world.getBuildFailureMs(2, failure);
                world.getQueuedRepairTarget(2, 0, target);
                world.getProducerId(target.get(JAVA_INT, 0), producer);
                if (kind.get(JAVA_INT, 0) != RwWorld.INCOME_EXTRACTOR_115 || failure.get(JAVA_INT, 0) != -9999 ||
                    target.get(JAVA_INT, 0) != 3 || producer.get(JAVA_INT, 0) != 2) {
                    throw new AssertionError("Extractor placement mismatch");
                }
                for (int i = 0; i < 1050; i++) world.step(1);
                world.addCredits(0, 1400);
                world.tryUpgrade(3, 2, false, accepted);
                world.step(1667);
                var income = arena.allocate(RwWorld.INCOME_STATE);
                world.getIncome(3, income);
                world.getHealth(3, health);
                if (RwWorld.word(accepted, 0) != 1 || RwWorld.word(income, 1) != 2 || health.get(JAVA_FLOAT, 4) != 1000) {
                    throw new AssertionError("Extractor upgrade mismatch");
                }
                world.addCredits(0, 12000);
                world.tryUpgrade(3, 3, false, accepted);
                world.step(3334);
                world.tryConvertExtractor(3, RwWorld.INCOME_EXTRACTOR_OVERCLOCKED, false, accepted);
                world.getQueuedExtractorKind(3, 0, kind);
                world.step(5000);
                world.getIncome(3, income);
                if (RwWorld.word(accepted, 0) != 1 || RwWorld.word(kind, 0) != RwWorld.INCOME_EXTRACTOR_OVERCLOCKED ||
                    RwWorld.word(income, 0) != RwWorld.INCOME_EXTRACTOR_OVERCLOCKED) {
                    throw new AssertionError("Extractor conversion mismatch");
                }
                world.commandReclaim(2, 3, false);
                world.getQueuedReclaimTarget(2, 0, target);
                for (int i = 0; i < 1109; i++) world.step(1);
                if (world.count() != 3) throw new AssertionError("Extractor reclaimed too early");
                world.step(1);
                if (RwWorld.word(target, 0) != 3 || world.count() != 2) {
                    throw new AssertionError("Extractor reclaim mismatch");
                }
            }
        }
    }
}
