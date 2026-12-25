import java.lang.foreign.*;
import java.nio.file.Path;
import java.util.StringJoiner;
import static java.lang.foreign.ValueLayout.*;

public final class Health {
    private static void dump(MemorySegment... values) {
        var text = new StringJoiner(" ");
        for (var value : values) {
            for (long offset=0; offset<value.byteSize(); offset+=4) {
                text.add(String.format("%08x", value.get(JAVA_INT,offset)));
            }
        }
        System.out.println(text);
    }

    public static void main(String[] args) throws Throwable {
        try (var arena = Arena.ofConfined(); var combat = new RwCombat(Path.of(args[0]))) {
            var state = arena.allocate(RwCombat.HEALTH);
            state.set(JAVA_FLOAT,0,100); state.set(JAVA_FLOAT,4,100);
            state.set(JAVA_FLOAT,8,10); state.set(JAVA_FLOAT,12,10); state.set(JAVA_FLOAT,28,1);
            var factors = arena.allocateFrom(JAVA_FLOAT,2,.5f,3);
            var result = arena.allocate(RwCombat.RESULT);
            combat.damage(state,6,factors,7,42,result);
            dump(state,result);
            factors.set(JAVA_FLOAT,4,.25f);
            combat.repair(state,10,factors);
            dump(state);
            combat.damage(state,150,MemorySegment.NULL,0,43,result);
            dump(state,result);
        }
        try (var arena = Arena.ofConfined()) {
            var config = arena.allocateFrom(JAVA_INT,2,64,64,20,20,42,0);
            try (var world = new RwWorld(Path.of(args[0]),config)) {
                var unit = arena.allocate(RwWorld.UNIT);
                RwWorld.putFloat(unit,RwWorld.Y_SCALE,1);
                RwWorld.putFloat(unit,RwWorld.RADIUS,1); RwWorld.putFloat(unit,RwWorld.MASS,1);
                for (int id : new int[]{1,7}) {
                    RwWorld.putInt(unit,RwWorld.ID,id); world.add(unit);
                }
                var state = arena.allocate(RwCombat.HEALTH);
                state.set(JAVA_FLOAT,0,100); state.set(JAVA_FLOAT,4,100);
                state.set(JAVA_FLOAT,8,10); state.set(JAVA_FLOAT,12,10); state.set(JAVA_FLOAT,28,1);
                var factors = arena.allocateFrom(JAVA_FLOAT,2,.5f,3);
                var result = arena.allocate(RwCombat.RESULT);
                world.setHealth(1,state);
                world.healthDamage(1,6,factors,7,result);
                world.getHealth(1,state); dump(state,result);
                factors.set(JAVA_FLOAT,4,.25f);
                world.healthRepair(1,10,factors);
                world.getHealth(1,state); dump(state);
                world.collide(0,43,1);
                world.healthDamage(1,150,MemorySegment.NULL,0,result);
                world.getHealth(1,state); dump(state,result);
            }
        }
        try (var arena = Arena.ofConfined(); var combat = new RwCombat(Path.of(args[0]))) {
            var turret = arena.allocateFrom(JAVA_FLOAT,0,4,8,1,2);
            var remaining = arena.allocate(JAVA_FLOAT);
            for (float[] input : new float[][]{{1,.25f},{1,.25f},{-179,1}}) {
                combat.turnTurret(turret,input[0],input[1],remaining);
                dump(turret,remaining);
            }
        }
    }
}
