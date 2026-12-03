import java.io.*;
import java.lang.reflect.*;
import java.nio.charset.StandardCharsets;
import java.nio.file.*;
import java.util.*;
import org.objectweb.asm.*;

/** 直接调用原版基础受击/修复方法，仅记录死亡回调边界，不实现数值公式。 */
public final class ReferenceHealth implements Opcodes {
    final ReferenceUnits ref;
    final Class<?> fixture, projectile;
    final Method damage, repair;
    final String[] fields;
    final Map<Integer,Object> attackers=new HashMap<>();
    final IdentityHashMap<Object,Integer> identities=new IdentityHashMap<>();

    ReferenceHealth(boolean apk,Path jar) throws Exception {
        ref=new ReferenceUnits(apk,jar);
        projectile=Class.forName(ref.prefix+"game.f");
        ReferenceMath.verifySource(projectile,jar);
        var loader=new ReferenceUnits.Loader();
        Class<?> base=ReferenceUnits.fixture(loader,ref.unitBase,"HealthBase",Map.of());
        var writer=new ClassWriter(ClassWriter.COMPUTE_MAXS);
        writer.visit(V17,ACC_PUBLIC,"HealthFixture",null,org.objectweb.asm.Type.getInternalName(base),null);
        writer.visitField(ACC_PUBLIC,"deathRequested","Z",null,null).visitEnd();
        var method=writer.visitMethod(ACC_PUBLIC,apk ? "be":"bv","()V",null,null);
        method.visitCode(); method.visitVarInsn(ALOAD,0); method.visitInsn(ICONST_1);
        method.visitFieldInsn(PUTFIELD,"HealthFixture","deathRequested","Z");
        method.visitInsn(RETURN); method.visitMaxs(0,0); method.visitEnd(); writer.visitEnd();
        fixture=loader.define("HealthFixture",writer.toByteArray());
        damage=ref.unitBase.getMethod("a",ref.unitBase,float.class,projectile);
        repair=apk ? projectile.getMethod("a",ref.unitBase,ref.unitBase,float.class,projectile)
                   : ref.unitBase.getMethod("b",ref.unitBase,float.class,projectile);
        fields=(apk ? "cw cx cz cC cA cB cE co bu bv bX":"cu cv cx cA cy cz cC cm bs bt bV").split(" ");
    }

    Object attacker(int identity) throws Exception {
        if (identity==0) return null;
        Object found=attackers.get(identity);
        if (found==null) {
            found=ReferenceUnits.UNSAFE.allocateInstance(fixture);
            attackers.put(identity,found); identities.put(found,identity);
        }
        return found;
    }

    void run(Path input,Path output) throws Exception {
        try (var in=new Scanner(input);var out=new PrintWriter(output.toFile(),StandardCharsets.UTF_8)) {
            Object unit=null;
            while (in.hasNext()) {
                String mode=in.next();
                boolean following=mode.startsWith("next_");
                if (following) mode=mode.substring(5);
                if (!mode.equals("damage") && !mode.equals("repair")) throw new IllegalArgumentException(mode);
                int[] v=ReferenceUnits.read(in,18);
                if (!following) {
                    unit=ReferenceUnits.UNSAFE.allocateInstance(fixture);
                    for (int i=0;i<8;++i) ReferenceUnits.set(unit,fields[i],Float.intBitsToFloat(v[i]));
                    ReferenceUnits.set(unit,fields[8],v[8]);
                    ReferenceUnits.set(unit,fields[9],attacker(v[9]));
                    ReferenceUnits.set(unit,fields[10],v[10]!=0);
                }
                if (unit==null) throw new IllegalArgumentException("Continuation without initial state");
                ReferenceUnits.set(unit,"deathRequested",false);
                Object shot=null;
                if (v[17]!=0) {
                    shot=ReferenceUnits.UNSAFE.allocateInstance(projectile);
                    for (int i=0;i<3;++i) ReferenceUnits.set(shot,new String[]{"ak","al","am"}[i],Float.intBitsToFloat(v[11+i]));
                    ReferenceUnits.set(shot,"ai",1f); ReferenceUnits.set(shot,"aj",1f);
                    Class<?> definition=ReferenceUnits.field(projectile,"g").getType();
                    ReferenceMath.verifySource(definition,Path.of(projectile.getProtectionDomain().getCodeSource().getLocation().toURI()));
                    ReferenceUnits.set(shot,"g",ReferenceUnits.UNSAFE.allocateInstance(definition));
                }
                ReferenceUnits.set(ref.engine,ref.apk ? "bv":"by",v[16]);
                float amount=Float.intBitsToFloat(v[14]);
                float remaining=0;
                if (mode.equals("damage")) {
                    remaining=(Float)damage.invoke(unit,attacker(v[15]),amount,shot);
                } else if (ref.apk) {
                    // APK 将基础修复内联到弹道入口。正修复量与存活单位才进入这段真实分支。
                    if (!(amount>0) || (Boolean)ReferenceUnits.get(unit,fields[10]))
                        throw new IllegalArgumentException("APK repair requires alive target and positive amount");
                    repair.invoke(null,null,unit,-amount,shot);
                } else repair.invoke(unit,null,amount,shot);
                for (int i=0;i<9;++i) ReferenceUnits.bits(out,ReferenceUnits.get(unit,fields[i]));
                Object last=ReferenceUnits.get(unit,fields[9]);
                ReferenceUnits.bits(out,last==null ? 0:identities.get(last));
                ReferenceUnits.bits(out,ReferenceUnits.get(unit,fields[10]));
                if (mode.equals("damage")) {
                    ReferenceUnits.bits(out,remaining);
                    ReferenceUnits.bits(out,ReferenceUnits.get(unit,"deathRequested"));
                }
                out.println();
            }
        }
    }

    public static void main(String[] args) throws Exception {
        new ReferenceHealth(args[3].equals("apk"),Path.of(args[2])).run(Path.of(args[0]),Path.of(args[1]));
    }
}
