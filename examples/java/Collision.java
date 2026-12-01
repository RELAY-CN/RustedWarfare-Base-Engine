import java.lang.foreign.*;
import java.lang.invoke.MethodHandle;
import java.nio.file.Path;
import static java.lang.foreign.ValueLayout.*;

/** JDK 22+ 标准 FFM：不依赖 JNI 或第三方 JAR。 */
public final class Collision {
    static final MemoryLayout MOTION = MemoryLayout.structLayout(
        MemoryLayout.sequenceLayout(17, JAVA_FLOAT), MemoryLayout.sequenceLayout(4, JAVA_INT));
    static final MemoryLayout BODY = MemoryLayout.structLayout(
        MemoryLayout.sequenceLayout(8, JAVA_FLOAT), MemoryLayout.sequenceLayout(12, JAVA_INT));
    static MethodHandle bind(SymbolLookup lib, String name, FunctionDescriptor signature) {
        return Linker.nativeLinker().downcallHandle(lib.find(name).orElseThrow(), signature);
    }
    static void f(MemorySegment memory, int index, float value) { memory.set(JAVA_FLOAT,index*4L,value); }
    static void i(MemorySegment memory, int index, int value) { memory.set(JAVA_INT,index*4L,value); }
    static float f(MemorySegment memory, int index) { return memory.get(JAVA_FLOAT,index*4L); }
    public static void main(String[] args) throws Throwable {
        try (Arena arena = Arena.ofConfined()) {
            var lib = SymbolLookup.libraryLookup(Path.of(args[0]).toAbsolutePath(), arena);
            var noArgs = FunctionDescriptor.of(JAVA_INT);
            if ((int)bind(lib,"rw_abi_version",noArgs).invokeExact() != 1 ||
                (int)bind(lib,"rw_motion_size",noArgs).invokeExact() != MOTION.byteSize() ||
                (int)bind(lib,"rw_body_size",noArgs).invokeExact() != BODY.byteSize() ||
                (int)bind(lib,"rw_check_float_environment",noArgs).invokeExact() != 0)
                throw new IllegalStateException("Incompatible ABI/float environment");
            var move = bind(lib,"rw_motion_step",FunctionDescriptor.of(JAVA_INT,ADDRESS,JAVA_FLOAT));
            var pair = bind(lib,"rw_collision_pair",FunctionDescriptor.of(JAVA_INT,ADDRESS,ADDRESS,JAVA_FLOAT,JAVA_INT));
            var motion = arena.allocate(MOTION);
            f(motion,10,2); f(motion,13,1); f(motion,9,1); f(motion,6,45);
            if ((int)move.invokeExact(motion,1f) != 0) throw new IllegalStateException("motion failed");
            var a = arena.allocate(BODY); var b = arena.allocate(BODY);
            f(a,0,f(motion,0)); f(a,1,f(motion,1)); f(b,0,12);
            for (var body : new MemorySegment[]{a,b}) {
                f(body,4,10); f(body,5,3000); i(body,9,1); i(body,14,1); i(body,15,1);
            }
            i(a,8,1); i(b,8,2);
            if ((int)pair.invokeExact(a,b,1f,42) != 1) throw new IllegalStateException("expected collision");
            float[] values = {f(motion,0),f(motion,1),f(a,2),f(a,3),f(b,2),f(b,3)};
            for (int index=0; index<values.length; ++index) {
                if (index>0) System.out.print(" ");
                System.out.printf("%08x",Float.floatToRawIntBits(values[index]));
            }
            System.out.println();
        }
    }
}
