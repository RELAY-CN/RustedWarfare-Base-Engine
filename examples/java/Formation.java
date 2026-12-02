import java.lang.foreign.*;
import java.nio.file.Path;
import static java.lang.foreign.ValueLayout.*;

public final class Formation {
    public static void main(String[] args) throws Throwable {
        try (var arena = Arena.ofConfined()) {
            var config = arena.allocateFrom(JAVA_INT, 3,32,32,20,20,0,0);
            try (var world = new RwWorld(Path.of(args[0]), config)) {
                var cells = arena.allocate(RwWorld.TILE_COST, 1024);
                for (int i=0; i<1024; ++i) cells.set(JAVA_BYTE,4L*i+3,(byte)4);
                world.setCostLayer(RwWorld.MOVE_LAND, cells);
                var ids = arena.allocateFrom(JAVA_INT, 1,2,3);
                var order = arena.allocate(RwWorld.MOVE_ORDER);
                RwWorld.putFloat(order,0,475f); RwWorld.putFloat(order,1,325f);
                RwWorld.putInt(order,2,RwWorld.PATH_LOCKSTEP);
                var unit = arena.allocate(RwWorld.UNIT);
                RwWorld.putInt(unit,RwWorld.FLAGS,RwWorld.ORDERABLE|RwWorld.MOBILE|RwWorld.CAN_MOVE|RwWorld.COLLIDABLE|RwWorld.ACTIVE);
                RwWorld.putFloat(unit,RwWorld.MASS,100f); RwWorld.putFloat(unit,RwWorld.RADIUS,8f);
                RwWorld.putFloat(unit,RwWorld.Y,120f); RwWorld.putFloat(unit,RwWorld.SPEED,1.5f);
                RwWorld.putFloat(unit,RwWorld.Y_SCALE,1f); RwWorld.putFloat(unit,RwWorld.TURN_SPEED,4f);
                RwWorld.putFloat(unit,RwWorld.ACCELERATION,.12f); RwWorld.putFloat(unit,RwWorld.DECELERATION,.1f);
                for (int id=1; id<=3; ++id) {
                    RwWorld.putInt(unit,RwWorld.ID,id); RwWorld.putFloat(unit,RwWorld.X,100+14*id);
                    world.add(unit);
                }
                world.commandMove(ids,order,0);
                var queued=arena.allocate(RwWorld.MOVE_ORDER);
                world.getQueuedMove(1,0,queued);
                if (order.mismatch(queued)!=-1) throw new AssertionError("Queued order differs");
                var collision = arena.allocate(RwWorld.COLLISION);
                var group = arena.allocate(RwWorld.FORMATION);
                for (int steps : new int[]{60,90}) {
                    for (int i=0; i<steps; ++i) world.step(1f);
                    for (int id=1; id<=3; ++id) {
                        world.get(id,unit,collision); world.getFormation(id,group);
                        System.out.printf("%d %d %d %08x %08x%n",id,RwWorld.word(unit,RwWorld.LEADER_ID),
                            RwWorld.word(group,RwWorld.FORMATION_SIZE),RwWorld.word(unit,RwWorld.X),RwWorld.word(unit,RwWorld.Y));
                    }
                    if (steps==60) world.clearMoves(3);
                }
            }
        }
    }
}
