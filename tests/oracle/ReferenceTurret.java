import java.io.*;
import java.lang.reflect.*;
import java.nio.charset.StandardCharsets;
import java.nio.file.*;
import java.util.*;

/** 在真实可下令单位上执行炮塔转向，只以虚方法提供类型参数。 */
public final class ReferenceTurret {
    final ReferenceUnits ref;
    final Class<?> fixture, turretType;
    final Method turn;
    final String turretField;

    ReferenceTurret(boolean apk, Path jar) throws Exception {
        ref=new ReferenceUnits(apk,jar);
        fixture=ReferenceUnits.fixture(new ReferenceUnits.Loader(),ref.orderable,"TurretFixture",Map.of(
            "c(I)F","turnSpeed",(apk ? "r" : "w")+"(I)F","turnAcceleration",
            (apk ? "t" : "y")+"(I)F","turnDeceleration"));
        turretField=apk ? "cN" : "cL";
        turretType=ReferenceUnits.field(ref.unitBase,turretField).getType().getComponentType();
        ReferenceMath.verifySource(turretType,jar);
        turn=ref.orderable.getDeclaredMethod("a",float.class,float.class,int.class);
    }

    void run(Path input, Path output) throws Exception {
        try (var in=new Scanner(input); var out=new PrintWriter(output.toFile(),StandardCharsets.UTF_8)) {
            Object unit=null, turret=null;
            while (in.hasNext()) {
                String mode=in.next();
                if (!mode.equals("turn") && !mode.equals("next_turn")) throw new IllegalArgumentException(mode);
                int[] values=ReferenceUnits.read(in,7);
                if (mode.equals("turn")) {
                    unit=ReferenceUnits.UNSAFE.allocateInstance(fixture);
                    turret=ReferenceUnits.UNSAFE.allocateInstance(turretType);
                    Object array=Array.newInstance(turretType,1);
                    Array.set(array,0,turret);
                    ReferenceUnits.set(unit,turretField,array);
                    ReferenceUnits.set(turret,"a",Float.intBitsToFloat(values[0]));
                    ReferenceUnits.set(turret,"c",Float.intBitsToFloat(values[1]));
                }
                if (unit==null) throw new IllegalArgumentException("Continuation without initial state");
                String[] parameters={"turnSpeed","turnAcceleration","turnDeceleration"};
                for (int i=0;i<parameters.length;++i)
                    ReferenceUnits.set(unit,parameters[i],Float.intBitsToFloat(values[i+2]));
                float remaining=(Float)turn.invoke(unit,Float.intBitsToFloat(values[6]),
                    Float.intBitsToFloat(values[5]),0);
                ReferenceUnits.bits(out,ReferenceUnits.get(turret,"a"));
                ReferenceUnits.bits(out,ReferenceUnits.get(turret,"c"));
                for (String parameter:parameters) ReferenceUnits.bits(out,ReferenceUnits.get(unit,parameter));
                ReferenceUnits.bits(out,remaining);
                out.println();
            }
        }
    }

    public static void main(String[] args) throws Exception {
        new ReferenceTurret(args[3].equals("apk"),Path.of(args[2])).run(Path.of(args[0]),Path.of(args[1]));
    }
}
