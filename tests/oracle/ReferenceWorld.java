import java.io.PrintWriter;
import java.lang.reflect.Method;
import java.lang.reflect.Array;
import java.nio.charset.StandardCharsets;
import java.nio.file.Path;
import java.util.*;

/** 直接运行原版空间索引及全局碰撞调度；这里只装载、读取状态，不重写算法。 */
public final class ReferenceWorld {
    final ReferenceUnits ref;
    final Path referenceJar;
    final Map<Integer,Object> objects = new HashMap<>();
    final Map<Integer,Object> teams = new HashMap<>();
    final IdentityHashMap<Object,Integer> ids = new IdentityHashMap<>();
    final Map<Integer,int[]> inputs = new HashMap<>();
    final List<Object> units;
    final Method dispatch;
    Object index;
    Object pathEngine;
    Object solver;
    Object formations;
    Method trace;
    Object[] moveTypes;
    int time, tick;
    static final Map<String,String> APK_FIELDS=Map.ofEntries(
        Map.entry("dl","dn"),Map.entry("dm","do"),Map.entry("dn","dp"),Map.entry("bU","bW"),
        Map.entry("cm","co"),Map.entry("cu","cw"),Map.entry("cv","cx"),Map.entry("cl","cn"),
        Map.entry("W","Y"),Map.entry("ad","af"),Map.entry("ae","ag"),Map.entry("Z","ab"),
        Map.entry("aa","ac"),Map.entry("aL","aN"),Map.entry("cb","cd"),Map.entry("cj","cl"),
        Map.entry("bQ","bS"),Map.entry("bX","bZ"),Map.entry("bT","bV"),Map.entry("cN","cP"),
        Map.entry("bV","bX"),Map.entry("cK","cM"),Map.entry("cO","cQ"),Map.entry("bz","bB"),
        Map.entry("aI","aK"),Map.entry("aJ","aL"),Map.entry("aK","aM"));
    String fieldName(Object o,String name) {
        if (!ref.apk) return name;
        if (o==ref.engine) return switch(name) { case "bL" -> "bI"; case "cc" -> "bZ";
            case "by" -> "bv"; case "bx" -> "bu"; default -> name; };
        return ref.unitBase.isInstance(o) ? APK_FIELDS.getOrDefault(name,name) : name;
    }
    void set(Object o,String name,Object value) throws Exception { ReferenceUnits.set(o,fieldName(o,name),value); }
    Object get(Object o,String name) throws Exception { return ReferenceUnits.get(o,fieldName(o,name)); }

    @SuppressWarnings("unchecked")
    ReferenceWorld(boolean apk,Path jar) throws Exception {
        referenceJar=jar;
        ref = new ReferenceUnits(apk, jar);
        units = (List<Object>)ReferenceUnits.field(ref.unitBase,apk ? "bG" : "bE").get(null);
        dispatch = ref.orderable.getDeclaredMethod("g",float.class);
        Class<?> spatial = Class.forName(ref.prefix + "game.units.f.c");
        ReferenceMath.verifySource(spatial,jar);
        if (!apk) set(ref.engine,"cd",ReferenceUnits.UNSAFE.allocateInstance(
            Class.forName(ref.prefix + "gameFramework.br")));
    }

    void create(int[] config) throws Exception {
        units.clear(); objects.clear(); teams.clear(); ids.clear(); inputs.clear();
        Object map = get(ref.engine,"bL");
        ReferenceUnits.set(map,ref.apk ? "D" : "C",config[1]);
        ReferenceUnits.set(map,ref.apk ? "E" : "D",config[2]);
        ReferenceUnits.set(map,"n",config[3]); ReferenceUnits.set(map,"o",config[4]);
        ReferenceUnits.set(map,"p",config[3]/2); ReferenceUnits.set(map,"q",config[4]/2);
        ReferenceUnits.set(map,"r",1f / config[3]); ReferenceUnits.set(map,"s",1f / config[4]);
        index = Class.forName(ref.prefix + "game.units.f.c").getConstructor().newInstance();
        index.getClass().getMethod("a",map.getClass()).invoke(index,map);
        set(ref.engine,"cc",index);
        time=config[5]; tick=config[6];
        set(ref.engine,"bx",tick);
        pathEngine=null;
        solver=null;
        formations=null;
    }

    void layer(int type, int[] cells) throws Exception {
        Object map = get(ref.engine,"bL");
        Class<?> costClass = Class.forName(ref.prefix + "gameFramework.k." + (ref.apk ? "h" : "i"));
        if (pathEngine == null) {
            Class<?> pathClass = ReferenceUnits.field(ref.engineBase, ref.apk ? "bR" : "bU").getType();
            pathEngine = ReferenceUnits.UNSAFE.allocateInstance(pathClass);
            set(pathEngine,"q",map);
            set(pathEngine,"s",((Number)get(map,ref.apk ? "D" : "C")).shortValue());
            set(pathEngine,"t",((Number)get(map,ref.apk ? "E" : "D")).shortValue());
            moveTypes = ReferenceUnits.field(costClass,"a").getType().getEnumConstants();
            set(pathEngine,"v",Array.newInstance(costClass,moveTypes.length));
            set(ref.engine,ref.apk ? "bR" : "bU",pathEngine);
        }
        Object cost = ReferenceUnits.UNSAFE.allocateInstance(costClass);
        set(cost,"a",moveTypes[type]);
        String[] fields = {"d","e","f","j"};
        for (int k=0;k<fields.length;k++) {
            byte[] data=new byte[cells.length];
            for (int i=0;i<data.length;i++) data[i]=(byte)(cells[i] >>> (8*k));
            set(cost,fields[k],data);
        }
        Array.set(get(pathEngine,"v"),type,cost);
    }

    Object reference(int id) {
        if (id == 0) return null;
        Object value = objects.get(id);
        if (value == null) throw new IllegalArgumentException("Unknown object " + id);
        return value;
    }

    void prepareSolver(boolean scheduled) throws Exception {
        Class<?> solverClass = Class.forName(ref.prefix+"gameFramework.k."+(ref.apk ? "n" : "o"));
        String widthField = ref.apk ? "D" : "C", heightField = ref.apk ? "E" : "D";
        if (solver == null) {
            Object map = get(ref.engine,"bL");
            Object ground = ReferenceUnits.UNSAFE.allocateInstance(ReferenceUnits.field(map.getClass(),"u").getType());
            set(ground,"n",get(map,widthField)); set(ground,"o",get(map,heightField));
            set(map,"u",ground);
            var init = solverClass.getDeclaredConstructor(pathEngine.getClass());
            init.setAccessible(true);
            solver = init.newInstance(pathEngine);
            solverClass.getMethod("a",map.getClass()).invoke(solver,map);
            for (int k=0;k<moveTypes.length;k++) {
                Object layer = Array.get(get(pathEngine,"v"),k);
                int width = ((Number)get(map,widthField)).intValue(), height = ((Number)get(map,heightField)).intValue();
                set(layer,"q",pathEngine); set(layer,"b",width); set(layer,"c",height);
                set(layer,"k",-99);
                if (k == 1 || k >= 4) {
                    var build = layer.getClass().getDeclaredMethod(ref.apk ? "a" : "b");
                    build.setAccessible(true); build.invoke(layer);
                } else set(layer,"j",null);
            }
            if (scheduled) {
                set(pathEngine,"o",solver); set(pathEngine,"p",true);
                set(pathEngine,"G",new Object());
                set(pathEngine,"I",new LinkedList<>()); set(pathEngine,"J",new LinkedList<>());
                for (String field : new String[]{ref.apk ? "bU" : "bX",ref.apk ? "bY" : "cb"})
                    set(ref.engine,field,ReferenceUnits.UNSAFE.allocateInstance(ReferenceUnits.field(ref.engineBase,field).getType()));
            }
        }
    }

    void path(Scanner in, PrintWriter out, boolean scheduled) throws Exception {
        int type = in.nextInt();
        short x = in.nextShort(), y = in.nextShort(), tx = in.nextShort(), ty = in.nextShort(), radius = in.nextShort();
        float angle = Float.intBitsToFloat(ReferenceUnits.read(in,1)[0]);
        boolean reverse = in.nextInt() != 0, wide = in.nextInt() != 0;
        int clearance = in.nextInt();
        prepareSolver(scheduled);
        Class<?> solverClass = solver.getClass();
        Class<?> requestClass = Class.forName(ref.prefix+"gameFramework.k."+(ref.apk ? "j" : "k"));
        Object request = ReferenceUnits.UNSAFE.allocateInstance(requestClass);
        set(request,"a",pathEngine);
        requestClass.getMethod("a",moveTypes[type].getClass(),short.class,short.class,Float.class,boolean.class)
            .invoke(request,moveTypes[type],x,y,Float.isNaN(angle) ? null : angle,reverse);
        requestClass.getMethod("a",short.class,short.class,short.class).invoke(request,tx,ty,radius);
        set(request,"p",wide); set(request,"q",clearance);
        if (scheduled) {
            int flags = in.nextInt(), mode = in.nextInt(), checks = in.nextInt();
            set(get(ref.engine,ref.apk ? "bU" : "bX"),ref.apk ? "C" : "B",mode == 1);
            set(get(ref.engine,ref.apk ? "bY" : "cb"),ref.apk ? "t" : "P",mode == 2);
            set(request,"r",(flags & 2) != 0);
            pathEngine.getClass().getMethod("a",requestClass,boolean.class).invoke(pathEngine,request,(flags & 4) != 0);
            for (int i=0; i<=checks; ++i) {
                if (i>0) {
                    float delta = Float.intBitsToFloat(ReferenceUnits.read(in,1)[0]);
                    pathEngine.getClass().getMethod(ref.apk ? "a" : "b",float.class).invoke(pathEngine,delta);
                }
                for (String field : new String[]{"s","t","u"}) ReferenceUnits.bits(out,get(request,field));
                List<?> points = (List<?>)requestClass.getMethod(ref.apk ? "b" : "a").invoke(request);
                ReferenceUnits.bits(out,points != null);
                if (points != null) writePoints(out,points);
            }
            out.println();
            return;
        }
        requestClass.getMethod("e").invoke(request);
        solverClass.getMethod("a",requestClass).invoke(solver,request);
        var solve = solverClass.getDeclaredMethod("e");
        solve.setAccessible(true);
        List<?> points = (List<?>)solve.invoke(solver);
        set(solver,"s",true);
        writePoints(out,points);
        out.println();
    }

    void writePoints(PrintWriter out, List<?> points) throws Exception {
        ReferenceUnits.bits(out,points.size());
        for (Object point : points) {
            ReferenceUnits.bits(out,raw(get(point,"a"))); ReferenceUnits.bits(out,raw(get(point,"b")));
        }
    }

    void route(Scanner in, PrintWriter out, boolean plan) throws Exception {
        prepareSolver(true);
        Object unit = reference(in.nextInt());
        int[] target = ReferenceUnits.read(in,2);
        float x = Float.intBitsToFloat(target[0]), y = Float.intBitsToFloat(target[1]);
        int flags = in.nextInt(), radius = in.nextInt();
        String px=ref.apk ? "m" : "o", py=ref.apk ? "n" : "p", counter=ref.apk ? "o" : "q";
        String path=ref.apk ? "aW" : "aU", nodes=ref.apk ? "ax" : "av";
        if (get(unit,nodes) == null) {
            Class<?> nodeType = ReferenceUnits.field(ref.orderable,nodes).getType().getComponentType();
            set(unit,nodes,Array.newInstance(nodeType,120));
        }
        set(get(ref.engine,ref.apk ? "bU" : "bX"),ref.apk ? "C" : "B",(flags & 1) != 0);
        if (plan) {
            boolean wide = in.nextInt() != 0;
            Method method = ref.orderable.getDeclaredMethod("a",float.class,float.class,int.class,boolean.class,boolean.class);
            method.setAccessible(true);
            method.invoke(unit,x,y,radius,wide,(flags & 2) != 0);
        } else {
            if ((float)get(unit,px) != x || (float)get(unit,py) != y) set(unit,counter,(byte)0);
            set(unit,px,x); set(unit,py,y);
            Method queue = ref.orderable.getMethod("a",float.class,float.class,int.class,boolean.class,boolean.class,boolean.class);
            set(unit,path,queue.invoke(unit,x,y,radius,false,(flags & 4) != 0,(flags & 2) != 0));
        }
        Method receive = ref.orderable.getDeclaredMethod("b",ref.engineBase);
        receive.setAccessible(true);
        int stages=in.nextInt();
        for (int i=0;i<=stages;++i) {
            if (i>0) {
                float delta=Float.intBitsToFloat(ReferenceUnits.read(in,1)[0]);
                set(ref.engine,"bx",++tick);
                receive.invoke(unit,ref.engine);
                pathEngine.getClass().getMethod(ref.apk ? "a" : "b",float.class).invoke(pathEngine,delta);
            }
            int count=(int)get(unit,ref.apk ? "ay" : "aw");
            for (Object value : new Object[]{get(unit,px),get(unit,py),get(unit,path)!=null,
                    get(unit,ref.apk ? "s" : "u"),count,get(unit,counter)}) ReferenceUnits.bits(out,raw(value));
            if (plan) ReferenceUnits.bits(out,get(unit,"cK"));
            for (int j=0;j<count;++j) {
                Object node=Array.get(get(unit,nodes),j);
                ReferenceUnits.bits(out,get(node,"a")); ReferenceUnits.bits(out,get(node,"b"));
            }
        }
        out.println();
    }

    void allocate(int[] v, boolean driver) throws Exception {
        int flags=v[34], id=v[25];
        Class<?> type=driver ? ref.driveFixture : (flags&1)!=0 ? ref.mobileFixture : (flags&2)!=0 ? ref.staticFixture : ref.baseFixture;
        Object u=ReferenceUnits.UNSAFE.allocateInstance(type);
        if (objects.putIfAbsent(id,u)!=null) throw new IllegalArgumentException("Duplicate ID");
        ids.put(u,id); units.add(u);
        set(u,"dl",-1); set(u,"dm",-1); set(u,"dn",-99);
        set(u,"bU",1);
    }

    void load(int[] v) throws Exception {
        int flags=v[34], id=v[25];
        Object u=reference(id);
        boolean orderable=ref.orderable.isInstance(u);
        if (orderable != ((flags&2)!=0) || ref.mobile.isInstance(u) != ((flags&1)!=0))
            throw new IllegalArgumentException("Changing unit class is unsupported");
        inputs.put(id,v.clone());
        if (orderable) {
            for (int j=0;j<21;++j) ReferenceUnits.set(u,ref.motionFields[j],
                j<17 ? (Object)Float.intBitsToFloat(v[j]) : v[j]!=0);
            set(u,"canMove",(flags&4)!=0);
            if (!ref.apk) set(u,"skipOrders",true);
            set(u,"cm",(flags&1024)!=0 ? 1f : 0f);
            set(u,"cu",100f); set(u,"cv",100f);
            // 此组验证覆盖空地运动；地图阻挡由独立真实地图夹具覆盖。
            set(u,"cl",1000000f);
            set(u,"W",Float.intBitsToFloat(v[23])); set(u,"c",Float.intBitsToFloat(v[24]));
            set(u,"ad",reference(v[28])); set(u,"ae",v[29]!=0);
            set(u,"Z",reference(v[32])); set(u,"aa",v[33]);
            set(u,"aL",v[36]); set(u,"cb",v[37]!=0);
        } else {
            for (int j : new int[]{0,1,4,5}) ReferenceUnits.set(u,ref.motionFields[j],Float.intBitsToFloat(v[j]));
        }
        set(u,"cj",Float.intBitsToFloat(v[21])); set(u,"mass",Float.intBitsToFloat(v[22]));
        set(u,"bQ",reference(v[27])); set(u,"divisor",v[30]); set(u,"handles",v[31]!=0);
        int team=v[26];
        if (!teams.containsKey(team)) {
            Object player=ReferenceUnits.UNSAFE.allocateInstance(Class.forName(ref.prefix + "game.e"));
            ReferenceUnits.set(player,ref.apk ? "l" : "k",team);
            ReferenceUnits.set(player,ref.apk ? "s" : "r",team);
            teams.put(team,player);
        }
        set(u,"bX",teams.get(team)); set(u,"bT",(flags&8)!=0);
        set(u,"airborne",(flags&16)!=0); set(u,"submerged",(flags&32)!=0);
        set(u,"cN",(flags&64)!=0 ? u : null); set(u,"bV",(flags&128)!=0);
        set(u,"cK",(flags&256)!=0); set(u,"cO",(flags&512)!=0 ? reference(1) : null);
        set(u,"bz",v[35]);
    }

    void advance(float delta, boolean move) throws Throwable {
        if (move) { time=(int)(time+delta*16.666666f); ++tick; }
        set(ref.engine,"by",time); set(ref.engine,"bx",tick);
        if (move) for (Object u:units) if (ref.orderable.isInstance(u)) ref.movement.invoke(u,delta);
        index.getClass().getMethod("a").invoke(index);
        dispatch.invoke(null,delta);
    }

    int raw(Object value) {
        return value instanceof Float ? Float.floatToRawIntBits((Float)value)
            : value instanceof Boolean ? ((Boolean)value ? 1 : 0) : ((Number)value).intValue();
    }
    int id(Object value) { return value==null ? 0 : ids.get(value); }

    void dump(PrintWriter out) throws Exception {
        ReferenceUnits.bits(out,time); ReferenceUnits.bits(out,tick); ReferenceUnits.bits(out,units.size());
        for (Object u:units) {
            int[] v=inputs.get(id(u)).clone();
            if (ref.orderable.isInstance(u)) {
                for (int j=0;j<21;++j) v[j]=raw(ReferenceUnits.get(u,ref.motionFields[j]));
                v[23]=raw(get(u,"W")); v[24]=raw(get(u,"c"));
                v[32]=id(get(u,"Z")); v[33]=raw(get(u,"aa"));
                v[36]=raw(get(u,"aL")); v[37]=raw(get(u,"cb"));
            } else {
                for (int j:new int[]{0,1,4,5}) v[j]=raw(ReferenceUnits.get(u,ref.motionFields[j]));
            }
            for (int value:v) ReferenceUnits.bits(out,value);
            if (ref.orderable.isInstance(u)) {
                ReferenceUnits.bits(out,raw(get(u,"aI")));
                Object[] list=(Object[])get(u,"aJ"); float[] scores=(float[])get(u,"aK");
                for (int j=0;j<10;++j) ReferenceUnits.bits(out,list==null ? 0 : id(list[j]));
                for (int j=0;j<10;++j) ReferenceUnits.bits(out,scores==null ? 0f : scores[j]);
            } else for (int j=0;j<21;++j) ReferenceUnits.bits(out,0);
            for (String f:new String[]{"bU","dl","dm","dn"}) ReferenceUnits.bits(out,raw(get(u,f)));
            if (pathEngine != null) {
                ReferenceUnits.bits(out,((Enum<?>)get(u,"moveType")).ordinal());
                for (String f:new String[]{"cl","b","a"}) ReferenceUnits.bits(out,raw(get(u,f)));
            }
        }
        out.println();
    }

    void form(Scanner in,PrintWriter out) throws Exception {
        boolean loose=in.nextInt()!=0;
        int count=in.nextInt();
        if (formations==null) {
            formations=Class.forName(ref.prefix+"gameFramework."+(ref.apk ? "al":"aa")).getConstructor().newInstance();
            set(formations,"a",1);
        }
        Object group=formations.getClass().getMethod(ref.apk ? "a":"b").invoke(formations);
        set(group,"f",loose);
        for (int i=0;i<count;++i) {
            Object unit=reference(in.nextInt());
            Object order=Array.get(get(unit,ref.apk ? "Q":"g"),0);
            set(order,"i",group);
        }
        set(ref.engine,"by",time);
        group.getClass().getMethod(ref.apk ? "b":"c").invoke(group);
        for (Object unit:units) {
            ReferenceUnits.bits(out,id(get(unit,"ad")));
            ReferenceUnits.bits(out,raw(get(unit,"ae")));
            String fields=ref.apk ? "ae ah al aj ap am an ao aq d e Z" : "ac af aj ah an ak al am ao d e X";
            for (String name:fields.split(" ")) ReferenceUnits.bits(out,raw(ReferenceUnits.get(unit,name)));
        }
        out.println();
    }

    @SuppressWarnings("unchecked")
    void command(Scanner in) throws Exception {
        int flags=in.nextInt(), count=in.nextInt();
        int[] target=ReferenceUnits.read(in,2);
        int pathFlags=in.nextInt();
        prepareSolver(true);
        set(get(ref.engine,ref.apk ? "bU":"bX"),ref.apk ? "C":"B",pathFlags!=0);
        if (formations==null) {
            formations=Class.forName(ref.prefix+"gameFramework."+(ref.apk ? "al":"aa")).getConstructor().newInstance();
            set(formations,"a",1);
        }
        set(ref.engine,ref.apk ? "bS":"bV",formations);
        Class<?> commandClass=Class.forName(ref.prefix+"gameFramework.e");
        ReferenceMath.verifySource(commandClass,referenceJar);
        Object command=commandClass.getConstructors()[0].newInstance(new Object[]{null});
        commandClass.getMethod("a",float.class,float.class).invoke(command,
            Float.intBitsToFloat(target[0]),Float.intBitsToFloat(target[1]));
        set(command,"e",(flags&1)!=0); set(command,"h",(flags&2)!=0);
        set(get(command,"j"),"j",(flags&4)!=0);
        List<Object> selected=(List<Object>)get(command,ref.apk ? "w":"v");
        for (int i=0;i<count;++i) {
            Object unit=reference(in.nextInt());
            selected.add(unit);
            for (String field:new String[]{ref.apk ? "Q":"g",ref.apk ? "ax":"av"})
                if (get(unit,field)==null)
                    set(unit,field,Array.newInstance(ReferenceUnits.field(ref.orderable,field).getType().getComponentType(),
                        field.equals(ref.apk ? "Q":"g") ? 30 : 120));
            if (!ref.apk) set(unit,"skipOrders",false);
        }
        set(ref.engine,"by",time);
        commandClass.getMethod(ref.apk ? "h":"k").invoke(command);
    }

    void run(Path input,Path output) throws Throwable {
        try (var in=new Scanner(input); var out=new PrintWriter(output.toFile(),StandardCharsets.UTF_8)) {
            while (in.hasNext()) {
                String operation=in.next();
                switch (operation) {
                    case "command" -> command(in);
                    case "form" -> form(in,out);
                    case "path", "schedule" -> path(in,out,operation.equals("schedule"));
                    case "route", "plan" -> route(in,out,operation.equals("plan"));
                    case "clear" -> ref.orderable.getMethod(ref.apk ? "at" : "az").invoke(reference(in.nextInt()));
                    case "driver" -> {
                        Object u=reference(in.nextInt());
                        int[] v=ReferenceUnits.read(in,3);
                        set(u,"reverseSpeed",Float.intBitsToFloat(v[0]));
                        set(u,"bearingScale",Float.intBitsToFloat(v[1]));
                        if (!ref.apk) set(u,"alignFirst",v[2]!=0);
                        else if (v[2]!=0) throw new IllegalArgumentException("APK first-node alignment is inlined");
                    }
                    case "follow", "move" -> {
                        Object unit = reference(in.nextInt());
                        String queue=ref.apk ? "Q" : "g";
                        if (get(unit,queue)==null)
                            set(unit,queue,Array.newInstance(ReferenceUnits.field(ref.orderable,queue).getType().getComponentType(),30));
                        boolean move=operation.equals("move");
                        float x=(float)get(unit,ref.apk ? "m" : "o"), y=(float)get(unit,ref.apk ? "n" : "p");
                        if (move) {
                            int[] target=ReferenceUnits.read(in,2);
                            x=Float.intBitsToFloat(target[0]); y=Float.intBitsToFloat(target[1]);
                            prepareSolver(true);
                            set(get(ref.engine,ref.apk ? "bU":"bX"),ref.apk ? "C":"B",in.nextInt()!=0);
                            String nodes=ref.apk ? "ax":"av";
                            if (get(unit,nodes)==null)
                                set(unit,nodes,Array.newInstance(ReferenceUnits.field(ref.orderable,nodes).getType().getComponentType(),120));
                        }
                        ref.orderable.getMethod(ref.apk ? "b" : "d",float.class,float.class).invoke(unit,
                            x,y);
                        if (!ref.apk) set(unit,"skipOrders",false);
                    }
                    case "travel", "orders", "march", "inspect" -> {
                        if (!operation.equals("inspect")) {
                            float delta=Float.intBitsToFloat(ReferenceUnits.read(in,1)[0]);
                            advance(delta,true);
                            pathEngine.getClass().getMethod(ref.apk ? "a" : "b",float.class).invoke(pathEngine,delta);
                        }
                        for (Object unit:units) {
                            for (String field:ref.motionFields) ReferenceUnits.bits(out,ReferenceUnits.get(unit,field));
                            for (Object value:new Object[]{get(unit,"cK"),get(unit,"W"),get(unit,ref.apk ? "ay":"aw"),
                                    get(unit,ref.apk ? "aW":"aU")!=null,id(get(unit,"Z")),get(unit,"aa")})
                                ReferenceUnits.bits(out,raw(value));
                            if (!operation.equals("travel")) {
                                int count=((Number)get(unit,ref.apk ? "O":"f")).intValue();
                                Object command=count==0 ? null : Array.get(get(unit,ref.apk ? "Q":"g"),0);
                                for (String coord:new String[]{"e","f"}) ReferenceUnits.bits(out,command==null ? 0f : get(command,coord));
                                ReferenceUnits.bits(out,count);
                                for (String field:(ref.apk ? "X aa q m n" : "V Y s o p").split(" "))
                                    ReferenceUnits.bits(out,ReferenceUnits.get(unit,field));
                                int n=(int)get(unit,ref.apk ? "ay":"aw");
                                for (Object value:new Object[]{get(unit,ref.apk ? "aW":"aU")!=null,get(unit,ref.apk ? "s":"u"),
                                        n,get(unit,ref.apk ? "o":"q")}) ReferenceUnits.bits(out,raw(value));
                                for (int i=0;i<n;++i) {
                                    Object node=Array.get(get(unit,ref.apk ? "ax":"av"),i);
                                    ReferenceUnits.bits(out,get(node,"a")); ReferenceUnits.bits(out,get(node,"b"));
                                }
                                if (operation.equals("march") || operation.equals("inspect")) {
                                    ReferenceUnits.bits(out,id(get(unit,"ad")));
                                    ReferenceUnits.bits(out,raw(get(unit,"ae")));
                                    ReferenceUnits.bits(out,get(unit,"c"));
                                    String fields=ref.apk ? "ae ah al aj ap am an ao aq d e Z" : "ac af aj ah an ak al am ao d e X";
                                    for (String name:fields.split(" ")) ReferenceUnits.bits(out,raw(ReferenceUnits.get(unit,name)));
                                }
                                if (operation.equals("inspect")) {
                                    for (int i=0;i<count;++i) {
                                        Object queued=Array.get(get(unit,ref.apk ? "Q":"g"),i);
                                        ReferenceUnits.bits(out,get(queued,"e"));
                                        ReferenceUnits.bits(out,get(queued,"f"));
                                    }
                                }
                            }
                        }
                        out.println();
                    }
                    case "new" -> create(ReferenceUnits.read(in,7));
                    case "add", "add_drivers" -> {
                        int n=in.nextInt(); int[][] values=new int[n][];
                        for (int j=0;j<n;++j) { values[j]=ReferenceUnits.read(in,38); allocate(values[j],operation.equals("add_drivers")); }
                        for (int[] value:values) load(value);
                    }
                    case "set" -> load(ReferenceUnits.read(in,38));
                    case "layer" -> {
                        int type=in.nextInt(), n=in.nextInt();
                        layer(type,ReferenceUnits.read(in,n));
                    }
                    case "terrain" -> {
                        int[] v=ReferenceUnits.read(in,5);
                        Object u=reference(v[0]);
                        set(u,"moveType",moveTypes[v[1]]);
                        set(u,"cl",Float.intBitsToFloat(v[2]));
                        set(u,"b",Float.intBitsToFloat(v[3]));
                        set(u,"a",v[4]);
                    }
                    case "trace" -> {
                        int kind = in.nextInt();
                        if (trace == null) {
                            trace = Class.forName(ref.prefix+"game.units.aq").getDeclaredMethod("a",
                                moveTypes[kind].getClass(), int.class,int.class,int.class,int.class,
                                int.class,int.class,int.class);
                            trace.setAccessible(true);
                        }
                        Object point = trace.invoke(null,moveTypes[kind],in.nextInt(),in.nextInt(),in.nextInt(),
                            in.nextInt(),in.nextInt(),in.nextInt(),in.nextInt());
                        ReferenceUnits.bits(out,point == null ? 0 : 1);
                        ReferenceUnits.bits(out,point == null ? 0 : get(point,"a"));
                        ReferenceUnits.bits(out,point == null ? 0 : get(point,"b"));
                        out.println();
                    }
                    case "remove", "despawn" -> {
                        Object u=reference(ReferenceUnits.read(in,1)[0]);
                        if (operation.equals("despawn")) {
                            ref.orderable.getMethod(ref.apk ? "at":"az").invoke(u);
                            Method release = ref.orderable.getDeclaredMethod(ref.apk ? "dg":"aI");
                            release.setAccessible(true);
                            release.invoke(u);
                        }
                        set(u,"bV",true);
                        index.getClass().getMethod("a",ref.unitBase).invoke(index,u);
                        if (!units.remove(u)) throw new IllegalArgumentException("Unit already removed");
                    }
                    case "collide" -> {
                        int[] v=ReferenceUnits.read(in,3); time=v[1]; tick=v[2];
                        advance(Float.intBitsToFloat(v[0]),false); dump(out);
                    }
                    case "step" -> { advance(Float.intBitsToFloat(ReferenceUnits.read(in,1)[0]),true); dump(out); }
                    case "dump" -> dump(out);
                    default -> throw new IllegalArgumentException(operation);
                }
            }
        }
    }
    public static void main(String[] args) throws Throwable {
        new ReferenceWorld(args[3].equals("apk"),Path.of(args[2])).run(Path.of(args[0]),Path.of(args[1]));
    }
}
