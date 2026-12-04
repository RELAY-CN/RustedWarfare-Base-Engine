import java.lang.foreign.*;
import java.nio.file.Path;
import static java.lang.foreign.ValueLayout.*;

public final class Lifecycle {
    public static void main(String[] args) throws Throwable {
        try (var arena = Arena.ofConfined()) {
            var config = arena.allocateFrom(JAVA_INT,2,64,64,20,20,-1,0);
            try (var world = new RwWorld(Path.of(args[0]),config)) {
                var unit = arena.allocate(RwWorld.UNIT);
                RwWorld.putFloat(unit,RwWorld.Y_SCALE,1);
                RwWorld.putFloat(unit,RwWorld.RADIUS,1);
                RwWorld.putFloat(unit,RwWorld.MASS,1);
                RwWorld.putInt(unit,RwWorld.ID,1);
                RwWorld.putInt(unit,RwWorld.FLAGS,1034);
                world.add(unit);
                var health = arena.allocate(RwCombat.HEALTH);
                health.set(JAVA_FLOAT,0,100); health.set(JAVA_FLOAT,4,100); health.set(JAVA_FLOAT,28,1);
                world.setHealth(1,health);
                world.enableLifecycle(1,RwWorld.KEEP_WRECK|RwWorld.CLEAR_COLLIDABLE,true);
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
            }
        }
    }
}
