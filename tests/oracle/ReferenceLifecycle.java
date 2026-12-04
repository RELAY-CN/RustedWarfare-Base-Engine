import java.io.*;
import java.lang.reflect.*;
import java.nio.charset.StandardCharsets;
import java.nio.file.*;
import java.util.*;

/** 运行真实死亡入口。单位类型回调只声明是否保留残骸；不覆盖死亡、移除或清理方法。 */
public final class ReferenceLifecycle {
    final ReferenceWorld world;
    final ReferenceUnits ref;
    final Class<?> fixture, objectBase, teamBase, projectile;
    final List<Object> objects;
    final List<Object> created=new ArrayList<>();
    final String[] healthFields;
    final Object unitType;
    boolean includeTargets;

    @SuppressWarnings("unchecked")
    ReferenceLifecycle(boolean apk,Path jar) throws Exception {
        world=new ReferenceWorld(apk,jar);
        ref=world.ref;
        objectBase=Class.forName(ref.prefix+"gameFramework."+(apk ? "ah":"w"));
        teamBase=Class.forName(ref.prefix+"game."+(apk ? "p":"n"));
        projectile=Class.forName(ref.prefix+"game.f");
        for (Class<?> type:new Class<?>[]{objectBase,teamBase,projectile}) ReferenceMath.verifySource(type,jar);
        objects=(List<Object>)ReferenceUnits.field(objectBase,apk ? "et":"er").get(null);
        unitType=ReferenceUnits.field(Class.forName(ref.prefix+"game.units."+(apk ? "cj":"ar")),"w").get(null);
        Class<?> definition=Class.forName(ref.prefix+"game.units."+(apk ? "el":"as"));
        fixture=ReferenceUnits.fixture((ReferenceUnits.Loader)ref.driveFixture.getClassLoader(),ref.driveFixture,"LifecycleUnit",Map.of(
            (apk ? "d":"e")+"()Z","keepWreck",
            (apk ? "q":"r")+"()"+org.objectweb.asm.Type.getDescriptor(definition),"unitType",
            (apk ? "aU":"bl")+"()I","activeTurrets"));
        String uiField=apk ? "bP":"bS";
        Class<?> ui=ReferenceUnits.field(ref.engineBase,uiField).getType();
        ReferenceUnits.set(ref.engine,uiField,ReferenceUnits.UNSAFE.allocateInstance(ui));
        healthFields=(apk ? "cw cx cz cC cA cB cE co bu bv bX":"cu cv cx cA cy cz cC cm bs bt bV").split(" ");
    }

    void create(int[] config) throws Exception {
        world.create(config);
        objects.clear(); created.clear();
        includeTargets=false;
        // 两个延迟列表也必须清理，不能让上一场景的待添加/删除污染后续场景。
        for (Class<?> type:new Class<?>[]{objectBase,ref.unitBase}) {
            Object delayed=ReferenceUnits.field(type,"a").get(null);
            delayed.getClass().getMethod("a").invoke(delayed);
            ((List<?>)delayed).clear();
        }
        world.set(ref.engine,"by",world.time);
    }

    @SuppressWarnings("unchecked")
    void add(int[] unit,int[] health,int keep,int registered) throws Exception {
        Object u=ReferenceUnits.UNSAFE.allocateInstance(fixture);
        int id=unit[25];
        if (world.objects.putIfAbsent(id,u)!=null) throw new IllegalArgumentException("Duplicate ID");
        world.ids.put(u,id); world.units.add(u); created.add(u); objects.add(u);
        world.set(u,"dl",-1); world.set(u,"dm",-1); world.set(u,"dn",-99); world.set(u,"bU",1);
        world.load(unit);
        ReferenceUnits.set(u,"unitType",unitType);
        ReferenceUnits.set(u,"keepWreck",keep!=0);
        ReferenceUnits.set(u,"activeTurrets",1);
        ReferenceUnits.set(u,ref.apk ? "ej":"eh",Integer.toUnsignedLong(id));
        ReferenceUnits.set(u,ref.apk ? "bN":"bL",true);
        for (Class<?> type:new Class<?>[]{objectBase,ref.unitBase}) {
            Object delayed=ReferenceUnits.field(type,"a").get(null);
            delayed.getClass().getMethod("a",Object.class).invoke(delayed,u);
            delayed.getClass().getMethod("a").invoke(delayed);
        }
        for (int i=0;i<8;++i) ReferenceUnits.set(u,healthFields[i],Float.intBitsToFloat(health[i]));
        ReferenceUnits.set(u,healthFields[8],health[8]);
        ReferenceUnits.set(u,healthFields[9],world.reference(health[9]));
        ReferenceUnits.set(u,healthFields[10],health[10]!=0);
        Object team=world.get(u,"bX");
        String cache=ref.apk ? "W":"T";
        if (ReferenceUnits.get(team,cache)==null)
            ReferenceUnits.set(team,cache,ReferenceUnits.field(teamBase,cache).getType().getConstructor().newInstance());
        if (registered!=0) teamBase.getMethod("c",ref.unitBase).invoke(null,u);
        ReferenceUnits.set(u,"moveType",Class.forName(ref.prefix+"game.units."+(ref.apk ? "cg":"ao")).getEnumConstants()[1]);
        for (String name:new String[]{ref.apk ? "Q":"g",ref.apk ? "ax":"av"})
            ReferenceUnits.set(u,name,Array.newInstance(ReferenceUnits.field(ref.orderable,name).getType().getComponentType(),
                name.equals(ref.apk ? "Q":"g") ? 30:120));
        world.index.getClass().getMethod("a",ref.unitBase).invoke(world.index,u);
    }

    void time(int ms) throws Exception { world.time=ms; world.set(ref.engine,"by",ms); }

    void targets(Scanner in) throws Exception {
        Object u=world.reference(in.nextInt()),target=world.reference(in.nextInt());
        int active=in.nextInt(),stored=in.nextInt();
        ReferenceUnits.set(u,ref.apk ? "T":"R",target);
        ReferenceUnits.set(u,"activeTurrets",active);
        Field field=ReferenceUnits.field(ref.unitBase,ref.apk ? "cN":"cL");
        Class<?> type=field.getType().getComponentType();
        Object array=stored==0 ? null:Array.newInstance(type,stored);
        for (int i=0;i<stored;++i) {
            Object turret=type.getConstructor().newInstance();
            ReferenceUnits.set(turret,"j",world.reference(in.nextInt()));
            Array.set(array,i,turret);
        }
        field.set(u,array);
        includeTargets=true;
    }

    void dump(PrintWriter out) throws Exception {
        ReferenceUnits.bits(out,world.time);
        ReferenceUnits.bits(out,world.units.size());
        for (Object u:world.units) ReferenceUnits.bits(out,world.id(u));
        ReferenceUnits.bits(out,objects.size());
        for (Object u:objects) ReferenceUnits.bits(out,world.id(u));
        for (Object u:created) {
            ReferenceUnits.bits(out,world.id(u));
            for (int i=0;i<9;++i) ReferenceUnits.bits(out,ReferenceUnits.get(u,healthFields[i]));
            ReferenceUnits.bits(out,world.id(ReferenceUnits.get(u,healthFields[9])));
            ReferenceUnits.bits(out,ReferenceUnits.get(u,healthFields[10]));
            long death=(Long)ReferenceUnits.get(u,ref.apk ? "bY":"bW");
            ReferenceUnits.bits(out,(int)death); ReferenceUnits.bits(out,(int)(death>>>32));
            for (Object value:new Object[]{world.units.contains(u),objects.contains(u),
                    ReferenceUnits.get(u,ref.apk ? "el":"ej"),ReferenceUnits.get(u,ref.apk ? "ca":"bY"),
                    world.get(u,"bT"),world.get(u,"dl"),world.get(u,"dm"),world.get(u,"dn"),
                    world.get(u,ref.apk ? "O":"f"),world.id(world.get(u,"ad")),world.get(u,"ae"),world.get(u,"c")})
                ReferenceUnits.bits(out,world.raw(value));
            String formation=ref.apk ? "ae ah al aj ap am an ao aq d e Z":"ac af aj ah an ak al am ao d e X";
            for (String name:formation.split(" ")) ReferenceUnits.bits(out,world.raw(ReferenceUnits.get(u,name)));
            for (Object value:new Object[]{world.get(u,"W"),world.get(u,ref.apk ? "ay":"aw"),
                    world.get(u,ref.apk ? "aW":"aU")!=null,world.get(u,"aI")})
                ReferenceUnits.bits(out,world.raw(value));
        }
        for (int team:new TreeSet<>(world.teams.keySet())) {
            ReferenceUnits.bits(out,team);
            Object cache=ReferenceUnits.get(world.teams.get(team),ref.apk ? "W":"T");
            for (String field:new String[]{"d","c","f"}) ReferenceUnits.bits(out,ReferenceUnits.get(cache,field));
        }
        if (includeTargets) for (Object u:created) {
            Object array=ReferenceUnits.get(u,ref.apk ? "cN":"cL");
            int stored=array==null ? 0:Array.getLength(array);
            ReferenceUnits.bits(out,world.id(ReferenceUnits.get(u,ref.apk ? "T":"R")));
            ReferenceUnits.bits(out,ReferenceUnits.get(u,"activeTurrets"));
            ReferenceUnits.bits(out,stored);
            for (int i=0;i<stored;++i)
                ReferenceUnits.bits(out,world.id(ReferenceUnits.get(Array.get(array,i),"j")));
        }
        out.println();
    }

    void run(Path input,Path output) throws Exception {
        try (var in=new Scanner(input);var out=new PrintWriter(output.toFile(),StandardCharsets.UTF_8)) {
            while (in.hasNext()) {
                String op=in.next();
                switch(op) {
                    case "new" -> create(ReferenceUnits.read(in,7));
                    case "add" -> add(ReferenceUnits.read(in,38),ReferenceUnits.read(in,11),in.nextInt(),in.nextInt());
                    case "targets" -> targets(in);
                    case "move" -> {
                        Object u=world.reference(in.nextInt()); int[] target=ReferenceUnits.read(in,2);
                        ref.orderable.getMethod(ref.apk ? "b":"d",float.class,float.class)
                            .invoke(u,Float.intBitsToFloat(target[0]),Float.intBitsToFloat(target[1]));
                    }
                    case "form" -> world.form(in,new PrintWriter(Writer.nullWriter()));
                    case "kill", "check", "erase" -> {
                        Object u=world.reference(in.nextInt()); time(in.nextInt());
                        String method=switch(op) { case "kill" -> ref.apk ? "be":"bv";
                            case "check" -> ref.apk ? "bM":"ch"; default -> "a"; };
                        ref.unitBase.getMethod(method).invoke(u);
                    }
                    case "damage" -> {
                        Object target=world.reference(in.nextInt()),source=world.reference(in.nextInt());
                        float amount=Float.intBitsToFloat(ReferenceUnits.read(in,1)[0]); time(in.nextInt());
                        ref.unitBase.getMethod("a",ref.unitBase,float.class,projectile).invoke(target,source,amount,null);
                    }
                    case "dump" -> dump(out);
                    default -> throw new IllegalArgumentException(op);
                }
            }
        }
    }

    public static void main(String[] args) throws Exception {
        new ReferenceLifecycle(args[3].equals("apk"),Path.of(args[2])).run(Path.of(args[0]),Path.of(args[1]));
    }
}
