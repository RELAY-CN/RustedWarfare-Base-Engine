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
                    world.add(unit);
                }
                for (int i=0;i<120;++i) world.step(1f);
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
            }
        }
    }
}
