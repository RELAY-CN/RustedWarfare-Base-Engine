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
    }
}
