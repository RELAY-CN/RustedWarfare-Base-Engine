import java.io.*;
import java.lang.reflect.*;
import java.nio.charset.StandardCharsets;
import java.nio.file.*;
import java.util.*;

/** 运行真实死亡入口。单位类型回调只声明是否保留残骸；不覆盖死亡、移除或清理方法。 */
public final class ReferenceLifecycle {
    final ReferenceWorld world;
    final ReferenceUnits ref;
    final Class<?> fixture, buildingFixture, objectBase, teamBase, projectile;
    final Object[] teamSlots;
    final List<Object> objects;
    final List<Object> created=new ArrayList<>();
    final String[] healthFields;
    final Object unitType;
    boolean includeTargets;
    boolean includeAttachments;
    boolean includeTransforms;
    boolean includeTargetTimers;
    boolean includeTurrets;
    boolean includeWeapons;
    final IdentityHashMap<Object,int[]> weaponDefinitions=new IdentityHashMap<>();
    final IdentityHashMap<Object,int[]> ammoDefinitions=new IdentityHashMap<>();
    final IdentityHashMap<Object,int[]> areaDefinitions=new IdentityHashMap<>();
    final IdentityHashMap<Object,Integer> targetClasses=new IdentityHashMap<>();
    record Shot(Object projectile,int slot,boolean specialAmmo) {}
    final List<Shot> shots=new ArrayList<>();
    final Set<Integer> accounts=new TreeSet<>();
    final IdentityHashMap<Object,Integer> producers=new IdentityHashMap<>();
    final String[] incomeTimers={null,"a","h","e"};
    boolean includeUpgrades;
    boolean includeProduction;
    boolean includeRepairs;
    boolean includePlacement;
    boolean includeReclaim;
    final List<Object> buildTypes = new ArrayList<>();
    final String[] combatFields, projectileFields;
    boolean includeTransport;
    boolean includeBuild;
    boolean includeTeams;
    boolean includeCargo;
    boolean includeUnload;
    final List<Integer> commandResults=new ArrayList<>();
    final Set<Object> falling=Collections.newSetFromMap(new IdentityHashMap<>());
    Class<?> customType, attachmentSlotType;
    boolean includeEvents;
    final IdentityHashMap<Object,Integer> eventTypes=new IdentityHashMap<>();
    final IdentityHashMap<Object,int[]> eventListeners=new IdentityHashMap<>();
    int mapCells;

    ReferenceLifecycle(boolean apk,Path jar) throws Exception {
        this(apk,jar,"");
    }

    @SuppressWarnings("unchecked")
    ReferenceLifecycle(boolean apk,Path jar,String mode) throws Exception {
        world=new ReferenceWorld(apk,jar);
        ref=world.ref;
        objectBase=Class.forName(ref.prefix+"gameFramework."+(apk ? "ah":"w"));
        teamBase=Class.forName(ref.prefix+"game."+(apk ? "p":"n"));
        teamSlots=(Object[])ReferenceUnits.field(teamBase,apk ? "j":"as").get(null);
        projectile=Class.forName(ref.prefix+"game.f");
        for (Class<?> type:new Class<?>[]{objectBase,teamBase,projectile}) ReferenceMath.verifySource(type,jar);
        objects=(List<Object>)ReferenceUnits.field(objectBase,apk ? "et":"er").get(null);
        unitType=ReferenceUnits.field(Class.forName(ref.prefix+"game.units."+(apk ? "cj":"ar")),"w").get(null);
        Class<?> definition=Class.forName(ref.prefix+"game.units."+(apk ? "el":"as"));
        var loader=(ReferenceUnits.Loader)ref.driveFixture.getClassLoader();
        Class<?> ordinary=ReferenceUnits.fixture(loader,ref.driveFixture,"LifecycleUnit",Map.of(
            (apk ? "d":"e")+"()Z","keepWreck",
            (apk ? "q":"r")+"()"+org.objectweb.asm.Type.getDescriptor(definition),"unitType",
            (apk ? "aU":"bl")+"()I","activeTurrets",
            (apk ? "k":"l")+"()Z","targetCapable",
            (apk ? "aP":"bf")+"()Z","canSearch",
            (apk ? "b":"d")+"("+org.objectweb.asm.Type.getDescriptor(ref.unitBase)+")Z","targetable",
            (apk ? "l":"m")+"()F","targetRange"));
        Class<?> turret=mode.isEmpty() ? ordinary : ReferenceUnits.fixture(loader,ordinary,"TurretUnit",Map.of(
            "c(I)F","slotSpeed",(apk ? "r":"w")+"(I)F","slotAcceleration",(apk ? "t":"y")+"(I)F","slotDeceleration",
            (apk ? "s":"x")+"(I)F","slotTolerance",(apk ? "q":"v")+"(I)I","slotParent",
            "b(IF)Z","slotIdle", "b(I)F","slotReload", (apk ? "C":"H")+"(I)F","slotRecoil",
            (apk ? "D":"I")+"(I)F","slotOut",(apk ? "E":"J")+"(I)F","slotReturn"),true);
        fixture=mode.equals("weapons") ? ReferenceUnits.fixture(loader,turret,"WeaponUnit",Map.of(
            "e(I)F","slotWarmup", "f(I)F","slotDecay", "g(I)F","slotBarrel",
            (apk ? "m":"r")+"(I)Z","slotEnabled", (apk ? "n":"s")+"(I)Z","slotContinuous",
            (apk ? "o":"t")+"(I)F","slotExtra", (apk ? "G":"L")+"(I)F","slotSpread",
            "a("+org.objectweb.asm.Type.getDescriptor(ref.unitBase)+"I)V","fire"),true) : turret;
        combatFields=(apk ? "bE cX cW cF":"bC cV cU cD").split(" ");
        projectileFields=((apk ? "eq er es":"eo ep eq")+" az K L t h J U").split(" ");
        Class<?> building=Class.forName(ref.prefix+"game.units.d."+(apk ? "f":"d"));
        ReferenceMath.verifySource(building,jar);
        Map<String,String> overrides=new LinkedHashMap<>(Map.of(
            "L()Z","keepWreck",
            (apk ? "q":"r")+"()"+org.objectweb.asm.Type.getDescriptor(definition),"unitType",
            (apk ? "aU":"bl")+"()I","activeTurrets",
            (apk ? "cB":"cZ")+"()F","anchorX",
            (apk ? "cC":"da")+"()F","anchorY"));
        if (!apk) overrides.put("a("+org.objectweb.asm.Type.getDescriptor(
            Class.forName(ref.prefix+"game.units.ab"))+")V","noop");
        buildingFixture=ReferenceUnits.fixture(new ReferenceUnits.Loader(),building,"LifecycleBuilding",overrides);
        String uiField=apk ? "bP":"bS";
        Class<?> ui=ReferenceUnits.field(ref.engineBase,uiField).getType();
        ReferenceUnits.set(ref.engine,uiField,ReferenceUnits.UNSAFE.allocateInstance(ui));
        healthFields=(apk ? "cw cx cz cC cA cB cE co bu bv bX":"cu cv cx cA cy cz cC cm bs bt bV").split(" ");
    }

    void create(int[] config) throws Exception {
        world.create(config);
        Arrays.fill(teamSlots,null);
        objects.clear(); created.clear();
        includeTargets=false; includeAttachments=false; mapCells=0;
        includeTransforms=false;
        includeTargetTimers=false; includeTurrets=false;
        includeWeapons=false; shots.clear(); weaponDefinitions.clear();
        ammoDefinitions.clear(); areaDefinitions.clear(); targetClasses.clear();
        accounts.clear(); producers.clear();
        includeUpgrades=false;
        includeProduction=false;
        includeRepairs=false;
        includePlacement=false;
        includeReclaim=false;
        ReferenceUnits.set(ref.engine,ref.apk ? "bG":"bJ",0);
        includeTransport=false;
        includeBuild=false;
        includeTeams=false;
        includeCargo=false; includeUnload=false;
        commandResults.clear();
        falling.clear();
        includeEvents=false; eventTypes.clear(); eventListeners.clear();
        if (customType!=null) ((List<?>)ReferenceUnits.field(customType,ref.apk ? "dY":"dW").get(null)).clear();
        // 两个延迟列表也必须清理，不能让上一场景的待添加/删除污染后续场景。
        for (Class<?> type:new Class<?>[]{objectBase,ref.unitBase}) {
            Object delayed=ReferenceUnits.field(type,"a").get(null);
            delayed.getClass().getMethod("a").invoke(delayed);
            ((List<?>)delayed).clear();
        }
        world.set(ref.engine,"by",world.time);
    }

    @SuppressWarnings("unchecked")
    void add(int[] unit,int[] health,int keep,int registered,boolean custom,int[] income) throws Exception {
        boolean building=income!=null || (keep&4)!=0;
        boolean orderable=(unit[34]&2)!=0;
        if (custom && customType==null) {
            customType=Class.forName(ref.prefix+"game.units.custom.j");
            attachmentSlotType=Class.forName(ref.prefix+"game.units.custom.b.n");
            for (Class<?> type:new Class<?>[]{customType,attachmentSlotType})
                ReferenceMath.verifySource(type,world.referenceJar);
        }
        Class<?> type=custom ? customType:building ? buildingFixture:orderable ? fixture:ref.baseFixture;
        if (income!=null) {
            String name=switch(income[0]) {
                case 1 -> ref.apk ? "j":"g";
                case 2 -> ref.apk ? "m":"h";
                case 3 -> ref.apk ? "g":"e";
                default -> throw new IllegalArgumentException("Resource building kind");
            };
            type=Class.forName(ref.prefix+"game.units.d."+name);
            ReferenceMath.verifySource(type,world.referenceJar);
        }
        Object u=ReferenceUnits.UNSAFE.allocateInstance(type);
        if (income!=null) {
            // 跳过素材构造，保留真实建筑的单位帧、工厂队列与收入方法。
            producers.put(u,income[0]);
            income(u,income);
            if (income[0] == 3) {
                ReferenceUnits.set(u, "r", 1);
            }
            Field queue=ReferenceUnits.field(type,"z");
            queue.set(u,queue.getType().getConstructor(ref.orderable).newInstance(u));
            Field mode=ReferenceUnits.field(ref.orderable,ref.apk ? "R":"P");
            mode.set(u,ReferenceUnits.field(mode.getType(),"d").get(null));
            ReferenceUnits.set(u,ref.apk ? "U":"S",10000f);
            Field slots=ReferenceUnits.field(ref.unitBase,ref.apk ? "cN":"cL");
            Class<?> turret=slots.getType().getComponentType();
            Object array=Array.newInstance(turret,1);
            Array.set(array,0,turret.getConstructor().newInstance());
            slots.set(u,array);
            if ((unit[34]&64)!=0) world.set(u,"cN",u);
        }
        if (custom) {
            Class<?> metadata=Class.forName(ref.prefix+"game.units.custom.l");
            Object definition=ReferenceUnits.UNSAFE.allocateInstance(metadata);
            ReferenceUnits.set(u,"x",definition);
            for (String name:new String[]{"h","gq","aA","eQ"})
                ReferenceUnits.set(definition,name,ReferenceUnits.field(metadata,name).getType().getConstructor().newInstance());
            ReferenceUnits.set(definition,"eZ",1);
            ReferenceUnits.set(definition,"fh",ReferenceUnits.field(metadata,"fh").getType().getEnumConstants()[1]);
            Object component=ReferenceUnits.field(Class.forName(ref.prefix+"game.units.custom.b.m"),"a").get(null);
            ((List<Object>)ReferenceUnits.get(definition,"h")).add(component);
            boolean cargoLifecycle=(keep&8)!=0;
            ReferenceUnits.set(definition,"fi",cargoLifecycle ? (keep&32)!=0:(keep&1)!=0);
            ReferenceUnits.set(definition,"bs",(keep&64)!=0);
            Class<?> logic=Class.forName(ref.prefix+"game.units.custom.logicBooleans.LogicBoolean");
            ReferenceUnits.set(definition,"eV",ReferenceUnits.field(logic,(keep&16)!=0 ? "trueBoolean":"falseBoolean").get(null));
            if (cargoLifecycle && (keep&1)!=0 && (keep&32)==0) {
                Field wreck=ReferenceUnits.field(metadata,"an");
                wreck.set(definition,ReferenceUnits.UNSAFE.allocateInstance(wreck.getType()));
            }
            ReferenceUnits.set(definition,"bB",-1);
            if (cargoLifecycle && Float.intBitsToFloat(health[7])<1) {
                // 原版 NONE 效果避免加载音频/粒子；未建成返回及后续真实移除保持原样。
                Object effect=ReferenceUnits.UNSAFE.allocateInstance(ReferenceUnits.field(metadata,"bx").getType());
                ReferenceUnits.set(effect,"b",ReferenceUnits.field(metadata,"gf").get(null));
                ReferenceUnits.set(definition,"bx",effect);
            }
            // 队伍登记读取类型造价与收入；使用真实的零资源定义。
            for (String name:new String[]{"ch","co","cv","cw"})
                ReferenceUnits.set(definition,name,ReferenceUnits.field(metadata,name).getType().getConstructor().newInstance());
            Field turrets=ReferenceUnits.field(metadata,"fQ");
            turrets.set(definition,Array.newInstance(turrets.getType().getComponentType(),0));
            // 创建时原版按队伍色索引贴图，无界面夹具保留十个空槽。
            Field images=ReferenceUnits.field(metadata,"ar");
            images.set(definition,Array.newInstance(images.getType().getComponentType(),10));
            ReferenceUnits.set(u,"B",ReferenceUnits.field(customType,"B").getType().getConstructor().newInstance());
            Field factory=ReferenceUnits.field(customType,ref.apk ? "dN":"dL");
            factory.set(u,factory.getType().getConstructor(ref.orderable).newInstance(u));
            // Unsafe 跳过字段初始化，真实活单位更新仍需原版动画状态对象。
            Field animation=ReferenceUnits.field(customType,"b");
            animation.set(u,animation.getType().getConstructor(customType).newInstance(u));
            ReferenceUnits.set(u,"y",ReferenceUnits.UNSAFE.allocateInstance(ReferenceUnits.field(customType,"y").getType()));
        }
        int id=unit[25];
        if (world.objects.putIfAbsent(id,u)!=null) throw new IllegalArgumentException("Duplicate ID");
        world.ids.put(u,id); world.units.add(u); created.add(u); objects.add(u);
        world.set(u,"dl",-1); world.set(u,"dm",-1); world.set(u,"dn",-99); world.set(u,"bU",1);
        if (unit[26]==-1 && !world.teams.containsKey(-1)) {
            // 装载和范围伤害都比较中立单例的引用，跨场景要清掉上次的建造登记。
            Object neutral=ReferenceUnits.field(teamBase,"i").get(null);
            Field cache=ReferenceUnits.field(teamBase,ref.apk ? "W":"T");
            cache.set(neutral,cache.getType().getConstructor().newInstance());
            world.teams.put(-1,neutral);
        }
        if (building || custom) {
            // 建筑不经过移动类装载；这里只装入基础单位字段，执行的死亡方法仍来自原版。
            ReferenceUnits.set(u,ref.motionFields[0],Float.intBitsToFloat(unit[0]));
            ReferenceUnits.set(u,ref.motionFields[1],Float.intBitsToFloat(unit[1]));
            ReferenceUnits.set(u,ref.motionFields[6],Float.intBitsToFloat(unit[6]));
            world.set(u,"cj",Float.intBitsToFloat(unit[21]));
            world.set(u,"bT",(unit[34]&8)!=0);
            int team=unit[26];
            if (!world.teams.containsKey(team)) {
                Object player=ReferenceUnits.UNSAFE.allocateInstance(Class.forName(ref.prefix+"game.e"));
                ReferenceUnits.set(player,ref.apk ? "l":"k",team);
                ReferenceUnits.set(player,ref.apk ? "s":"r",team);
                world.teams.put(team,player);
            }
            world.set(u,"bX",world.teams.get(team));
        } else world.load(unit);
        if (!custom && orderable && income==null) {
            ReferenceUnits.set(u,"unitType",unitType);
            ReferenceUnits.set(u,"keepWreck",(keep&1)!=0);
            ReferenceUnits.set(u,"activeTurrets",1);
            if (!building) ReferenceUnits.set(u,"targetable",true);
        }
        ReferenceUnits.set(u,ref.apk ? "cS":"cQ",-9999);
        ReferenceUnits.set(u,ref.apk ? "ej":"eh",Integer.toUnsignedLong(id));
        ReferenceUnits.set(u,ref.apk ? "bN":"bL",true);
        for (Class<?> base:new Class<?>[]{objectBase,ref.unitBase}) {
            Object delayed=ReferenceUnits.field(base,"a").get(null);
            delayed.getClass().getMethod("a",Object.class).invoke(delayed,u);
            delayed.getClass().getMethod("a").invoke(delayed);
        }
        for (int i=0;i<8;++i) ReferenceUnits.set(u,healthFields[i],Float.intBitsToFloat(health[i]));
        ReferenceUnits.set(u,ref.apk ? "cp":"cn",1.0f);
        ReferenceUnits.set(u,healthFields[8],health[8]);
        ReferenceUnits.set(u,healthFields[9],world.reference(health[9]));
        ReferenceUnits.set(u,healthFields[10],health[10]!=0);
        Object team=world.get(u,"bX");
        // 空间索引通过全局队伍表枚举敌军，Unsafe 构造的队伍需要显式登记。
        if (unit[26]>=0) teamSlots[unit[26]]=team;
        String cache=ref.apk ? "W":"T";
        if (ReferenceUnits.get(team,cache)==null)
            ReferenceUnits.set(team,cache,ReferenceUnits.field(teamBase,cache).getType().getConstructor().newInstance());
        if (registered!=0) teamBase.getMethod("c",ref.unitBase).invoke(null,u);
        if (!building && !custom && orderable) ReferenceUnits.set(u,"moveType",Class.forName(ref.prefix+"game.units."+(ref.apk ? "cg":"ao")).getEnumConstants()[1]);
        if (orderable) for (String name:new String[]{ref.apk ? "Q":"g",ref.apk ? "ax":"av"})
            ReferenceUnits.field(ref.orderable,name).set(u,Array.newInstance(ReferenceUnits.field(ref.orderable,name).getType().getComponentType(),
                name.equals(ref.apk ? "Q":"g") ? 30:120));
        world.index.getClass().getMethod("a",ref.unitBase).invoke(world.index,u);
    }

    void income(Object unit,int[] values) throws Exception {
        int kind=producers.get(unit);
        if (kind!=values[0]) throw new IllegalArgumentException("Building kind changed");
        if (kind!=3) ReferenceUnits.set(unit,kind==1 ? "b":"r",values[1]);
        ReferenceUnits.set(unit,incomeTimers[kind],Float.intBitsToFloat(values[2]));
    }

    Field upgradeAction(Object unit, int level) throws Exception {
        String name = switch (producers.get(unit)) {
            case 1 -> level == 2 ? "t" : "u";
            case 2 -> level == 2 ? "k" : "l";
            default -> throw new IllegalArgumentException("No upgrade action");
        };
        return ReferenceUnits.field(unit.getClass(), name);
    }

    void submitOrder(Object unit, Object action, boolean cancel) throws Exception {
        Object queue = ReferenceUnits.get(unit, "z");
        // 工厂的下单入口返回实际入队或取消的订单，失败返回 null。
        Method submit = queue.getClass().getMethod("a", Class.forName(ref.prefix + "game.units.a.s"), boolean.class,
            Class.forName("android.graphics.PointF"), ref.unitBase);
        Object result = submit.invoke(queue, action, cancel, null, null);
        commandResults.add(result == null ? 0 : 1);
    }

    void unitLimit(int id, int limit) throws Exception {
        Object cache = ReferenceUnits.get(world.teams.get(id), ref.apk ? "W" : "T");
        ReferenceUnits.set(cache, "a", limit);
        if (includeProduction) {
            return;
        }
        includeProduction = true;
        // 初始化指挥中心的真实动作表和工厂创建单位时读取的下一对象 ID。
        Class<?> types = Class.forName(ref.prefix + "game.units." + (ref.apk ? "cj" : "ar"));
        types.getMethod("h").invoke(ReferenceUnits.field(types, "e").get(null));
        Object net = ReferenceUnits.get(ref.engine, ref.apk ? "bU" : "bX");
        long last = world.objects.keySet().stream().mapToLong(Integer::toUnsignedLong).max().orElse(0);
        ReferenceUnits.set(net, "w", last + 1);
        emptyViewport();
    }

    void rally(Object unit, Scanner in) throws Exception {
        Class<?> point = Class.forName("android.graphics.PointF");
        Object target = null;
        if (in != null) {
            int[] xy = ReferenceUnits.read(in, 2);
            target = point.getConstructor(float.class, float.class).newInstance(
                Float.intBitsToFloat(xy[0]), Float.intBitsToFloat(xy[1]));
        }
        unit.getClass().getMethod("a", point).invoke(unit, target);
    }

    Object builderOrder(Object builder, boolean append) throws Exception {
        if (!append) {
            ref.orderable.getMethod(ref.apk ? "at" : "az").invoke(builder);
        }
        includeRepairs = true;
        return ref.orderable.getMethod(ref.apk ? "an" : "ap").invoke(builder);
    }

    @SuppressWarnings("unchecked")
    void prepareBuildingTypes() throws Exception {
        // 原版建造入口查询类型原型与建造者动作表。仅装入这两个建筑，省去全游戏素材初始化。
        Class<?> types = Class.forName(ref.prefix + "game.units." + (ref.apk ? "cj" : "ar"));
        Class<?> fabricator = Class.forName(ref.prefix + "game.units.d." + (ref.apk ? "m" : "h"));
        Field image = ReferenceUnits.field(fabricator, "a");
        image.set(null, ReferenceUnits.UNSAFE.allocateInstance(image.getType()));
        ReferenceUnits.field(types, "ae").set(null, new ArrayList<>());
        types.getMethod("h").invoke(ReferenceUnits.field(types, "h").get(null));
        for (int kind : new int[]{1, 2}) {
            Object type = ReferenceUnits.field(types, kind == 1 ? "a" : "J").get(null);
            types.getMethod("h").invoke(type);
            Class<?> building = kind == 1 ? Class.forName(ref.prefix + "game.units.d." + (ref.apk ? "j" : "g")) : fabricator;
            ReferenceMath.verifySource(building, world.referenceJar);
            Object prototype = building.getConstructor(boolean.class).newInstance(true);
            for (String field : (ref.apk ? "bH bI bJ" : "bF bG bH").split(" ")) {
                Map<Object, Object> cache = (Map<Object, Object>)ReferenceUnits.field(ref.unitBase, field).get(null);
                cache.put(type, prototype);
            }
            buildTypes.add(type);
        }
    }

    void build(Scanner in) throws Exception {
        Object builder = world.reference(in.nextInt());
        int kind = in.nextInt();
        int[] point = ReferenceUnits.read(in, 2);
        if (buildTypes.isEmpty()) {
            prepareBuildingTypes();
        }
        Object type = buildTypes.get(kind - 1);
        Class<?> definition = Class.forName(ref.prefix + "game.units." + (ref.apk ? "el" : "as"));
        Object order = builderOrder(builder, in.nextInt() != 0);
        order.getClass().getMethod("a", float.class, float.class, definition, int.class).invoke(order,
            Float.intBitsToFloat(point[0]), Float.intBitsToFloat(point[1]), type, 1);
        includePlacement = true;
        includeBuild = true;
    }

    void buildCost(Object target, int amount) throws Exception {
        Class<?> price = Class.forName(ref.prefix + "game.units.custom.d.b");
        Object cost = amount == 0 ? null : price.getMethod("a", int.class).invoke(null, amount);
        ReferenceUnits.field(ref.unitBase, ref.apk ? "bA" : "by").set(target, cost);
        includeRepairs = true;
    }

    void dumpRepairs(PrintWriter out) throws Exception {
        for (int id : accounts) {
            Object team = world.teams.get(id);
            Object cache = ReferenceUnits.get(team, ref.apk ? "ap" : "am");
            ReferenceUnits.bits(out, ReferenceUnits.get(team, ref.apk ? "aq" : "an"));
            ReferenceUnits.bits(out, !((List<?>)ReferenceUnits.get(cache, "a")).isEmpty());
        }
        Class<?> builder = Class.forName(ref.prefix + "game.units.e.b");
        for (Object unit : created) {
            Object price = baseValue(unit, ref.apk ? "bA" : "by");
            ReferenceUnits.bits(out, price == null ? 0 : ReferenceUnits.get(price, "b"));
            if (!builder.isInstance(unit)) {
                continue;
            }
            Object turret = Array.get(baseValue(unit, ref.apk ? "cN" : "cL"), 0);
            ReferenceUnits.bits(out, ReferenceUnits.get(turret, "f"));
            for (String field : (ref.apk ? "f aP aQ X q" : "h aN aO V s").split(" ")) {
                ReferenceUnits.bits(out, baseValue(unit, field));
            }
            Object orders = baseValue(unit, ref.apk ? "Q" : "g");
            int count = (int)baseValue(unit, ref.apk ? "O" : "f");
            if (includePlacement) {
                ReferenceUnits.bits(out, baseValue(unit, ref.apk ? "S" : "Q"));
            }
            for (int i = 0; i < count; i++) {
                Object order = Array.get(orders, i);
                int targetId = world.id(ReferenceUnits.get(order, "h"));
                boolean reclaim = includeReclaim && ((Enum<?>)ReferenceUnits.get(order, "a")).name().equals("reclaim");
                ReferenceUnits.bits(out, reclaim ? 0 : targetId);
                if (includeReclaim) ReferenceUnits.bits(out, reclaim ? targetId : 0);
                if (includePlacement) {
                    ReferenceUnits.bits(out, buildTypes.indexOf(ReferenceUnits.get(order, "b")) + 1);
                }
            }
        }
    }

    void dumpUpgrade(PrintWriter out, Object unit) throws Exception {
        int kind = producers.getOrDefault(unit, 0);
        Object queue = kind == 1 || kind == 2 ? ReferenceUnits.get(unit, "z") : null;
        List<?> items = queue == null ? List.of() : (List<?>)ReferenceUnits.get(queue, "c");
        if (items.size() > 1) {
            throw new IllegalStateException("Unexpected resource building queue length");
        }
        Object item = items.isEmpty() ? null : items.get(0);
        int target = 0;
        if (item != null) {
            Object key = ReferenceUnits.get(item, "j");
            for (int level = 2; level <= 3; level++) {
                Field action = upgradeAction(unit, level);
                Field index = ReferenceUnits.field(action.getType(), ref.apk ? "j" : "a");
                if (key.equals(index.get(action.get(null)))) {
                    target = level;
                }
            }
            if (target == 0) {
                throw new IllegalStateException("Unknown upgrade action");
            }
        }
        ReferenceUnits.bits(out, target);
        ReferenceUnits.bits(out, queue == null ? 0f : ReferenceUnits.get(queue, "e"));
        ReferenceUnits.bits(out, item == null ? 0f : ReferenceUnits.get(item, "m"));
    }

    void dumpProduction(PrintWriter out) throws Exception {
        for (int id : accounts) {
            Object cache = ReferenceUnits.get(world.teams.get(id), ref.apk ? "W" : "T");
            for (String key : List.of("a", "b", "e")) {
                ReferenceUnits.bits(out, ReferenceUnits.get(cache, key));
            }
        }
        for (Object unit : created) {
            Object queue = producers.containsKey(unit) ? ReferenceUnits.get(unit, "z") : null;
            List<?> items = queue == null ? List.of() : (List<?>)ReferenceUnits.get(queue, "c");
            Object rally = queue == null ? null : ReferenceUnits.get(queue, "b");
            ReferenceUnits.bits(out, items.size());
            ReferenceUnits.bits(out, queue == null ? 0f : ReferenceUnits.get(queue, "e"));
            ReferenceUnits.bits(out, items.isEmpty() ? 0f : ReferenceUnits.get(items.get(0), "m"));
            ReferenceUnits.bits(out, rally != null);
            ReferenceUnits.bits(out, rally == null ? 0f : ReferenceUnits.get(rally, ref.apk ? "x" : "a"));
            ReferenceUnits.bits(out, rally == null ? 0f : ReferenceUnits.get(rally, ref.apk ? "y" : "b"));
            Object producer = baseValue(unit, ref.apk ? "bw" : "bu");
            ReferenceUnits.bits(out, world.id(producer));
            if (producer == null || !world.units.contains(unit)) {
                continue;
            }
            for (int field : new int[]{0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 16, 17, 20}) {
                ReferenceUnits.bits(out, world.raw(baseValue(unit, ref.motionFields[field])));
            }
            for (String key : List.of("cj", "cl", "bz", "aL", "cb")) {
                ReferenceUnits.bits(out, world.raw(worldValue(unit, key)));
            }
            Object orders = baseValue(unit, ref.apk ? "Q" : "g");
            int count = ((Number)baseValue(unit, ref.apk ? "O" : "f")).intValue();
            for (int i = 0; i < count; i++) {
                Object order = Array.get(orders, i);
                ReferenceUnits.bits(out, ReferenceUnits.get(order, "e"));
                ReferenceUnits.bits(out, ReferenceUnits.get(order, "f"));
            }
        }
    }

    static double binary64(int[] words,int index) {
        return Double.longBitsToDouble(Integer.toUnsignedLong(words[index]) | ((long)words[index+1]<<32));
    }

    void teamEconomy(Scanner in) throws Exception {
        int id=in.nextInt();
        Object team=world.teams.get(id);
        int[] words=ReferenceUnits.read(in,6);
        ReferenceUnits.set(team,ref.apk ? "p":"o",binary64(words,0));
        ReferenceUnits.set(team,ref.apk ? "q":"p",binary64(words,2));
        ReferenceUnits.set(team,ref.apk ? "r":"q",words[4]);
        ReferenceUnits.set(team,ref.apk ? "x":"w",words[5]!=0);
        ReferenceUnits.set(team,ref.apk ? "y":"x",words[5]);
        ReferenceUnits.set(team,ref.apk ? "z":"y",true);
        Field resources=ReferenceUnits.field(teamBase,ref.apk ? "ap":"am");
        resources.set(team,resources.getType().getConstructor().newInstance());
        accounts.add(id);
    }

    void incomeMultiplier(float multiplier) throws Exception {
        // 通过原版联机房间设置让建筑自然读取倍率。
        Field field=ReferenceUnits.field(ref.engineBase,ref.apk ? "bU":"bX");
        Object net=ReferenceUnits.UNSAFE.allocateInstance(field.getType());
        Field setup=ReferenceUnits.field(field.getType(),ref.apk ? "aA":"ay");
        Object rules=ReferenceUnits.UNSAFE.allocateInstance(setup.getType());
        ReferenceUnits.set(rules,"h",multiplier);
        setup.set(net,rules);
        ReferenceUnits.set(net,ref.apk ? "G":"F",true);
        field.set(ref.engine,net);
    }

    void spend(int team,double amount) throws Exception {
        Object unit=null;
        for (Object candidate:created) if (world.get(candidate,"bX")==world.teams.get(team)) {
            unit=candidate;
            break;
        }
        if (unit==null) throw new IllegalArgumentException("No payer");
        // 原版可按 double 进度支付部分造价，造价为 1 时进度即实际金额。
        Class<?> cost=Class.forName(ref.prefix+"game.units.custom.d.b");
        ReferenceMath.verifySource(cost,world.referenceJar);
        Object price=cost.getMethod("a",int.class).invoke(null,1);
        boolean paid=(boolean)cost.getMethod("b",ref.unitBase,double.class).invoke(price,unit,amount);
        if (paid) cost.getMethod("a",ref.unitBase,double.class).invoke(price,unit,amount);
        commandResults.add(paid ? 1:0);
    }

    @SuppressWarnings("unchecked")
    void attachmentConfig(Scanner in) throws Exception {
        Object u=world.reference(in.nextInt());
        int collidable=in.nextInt(),count=in.nextInt();
        Object definition=ReferenceUnits.get(u,"x");
        ReferenceUnits.set(definition,"eC",collidable==0);
        List<Object> slots=(List<Object>)ReferenceUnits.get(definition,"aA");
        slots.clear();
        for (int i=0;i<count;++i) {
            Object slot=attachmentSlotType.getConstructor().newInstance();
            ReferenceUnits.set(slot,"a",(short)i); ReferenceUnits.set(slot,"v",in.nextInt()!=0);
            ReferenceUnits.set(slot,"l",true);
            slots.add(slot);
        }
        includeAttachments=true;
    }

    void attachmentTransforms(Scanner in) throws Exception {
        Object u=world.reference(in.nextInt()); int count=in.nextInt();
        List<?> slots=(List<?>)ReferenceUnits.get(ReferenceUnits.get(u,"x"),"aA");
        if (count!=slots.size()) throw new IllegalArgumentException("Transform count mismatch");
        for (Object slot:slots) {
            int[] values=ReferenceUnits.read(in,8);
            String[] fields={"c","d","e","G","f","g"};
            for (int i=0;i<6;++i) ReferenceUnits.set(slot,fields[i],Float.intBitsToFloat(values[i]));
            ReferenceUnits.set(slot,"r",values[6]!=0); ReferenceUnits.set(slot,"u",values[7]!=0);
            // 此组夹具只选择空间变换；其余组件副作用分别验收。
            for (String name:new String[]{"h","x","A","B","J","K","L","s"}) ReferenceUnits.set(slot,name,false);
        }
        includeTransforms=true;
    }

    void attachmentTargets(Scanner in) throws Exception {
        Object u=world.reference(in.nextInt()); int count=in.nextInt();
        List<?> slots=(List<?>)ReferenceUnits.get(ReferenceUnits.get(u,"x"),"aA");
        if (count!=slots.size()) throw new IllegalArgumentException("Target rule count mismatch");
        for (Object slot:slots) {
            int flags=in.nextInt();
            ReferenceUnits.set(slot,"K",(flags&1)!=0);
            ReferenceUnits.set(slot,"L",(flags&2)!=0);
            // 优先父目标需完整武器资格判断，本组只执行强制覆盖与补空两条真实分支。
            ReferenceUnits.set(slot,"J",false);
        }
        includeTargetTimers=true;
    }

    void pose(Scanner in) throws Exception {
        Object u=world.reference(in.nextInt()); int[] values=ReferenceUnits.read(in,5);
        String[] fields=ref.apk ? new String[]{"eq","er","es","ci"}:new String[]{"eo","ep","eq","cg"};
        for (int i=0;i<4;++i) ReferenceUnits.set(u,fields[i],Float.intBitsToFloat(values[i]));
        ReferenceUnits.set(u,ref.apk ? "ck":"ci",values[4]!=0);
    }

    void attachmentCargo(Scanner in) throws Exception {
        Object u=world.reference(in.nextInt()); int count=in.nextInt();
        Object definition=ReferenceUnits.get(u,"x");
        List<?> slots=(List<?>)ReferenceUnits.get(definition,"aA");
        if (count!=slots.size()) throw new IllegalArgumentException("Cargo slot count mismatch");
        boolean any=false;
        for (Object slot:slots) {
            boolean enabled=in.nextInt()!=0;
            ReferenceUnits.set(slot,"D",enabled); any|=enabled;
        }
        ReferenceUnits.set(definition,"aB",any);
    }

    void prepareUnloadUnits() throws Exception {
        for (Object unit:created) {
            if (!customType.isInstance(unit)) continue;
            Object definition=ReferenceUnits.get(unit,"x");
            Field turrets=ReferenceUnits.field(definition.getClass(),"fQ");
            Object values=turrets.get(definition);
            int count=Math.max(1,Array.getLength(values));
            if (count!=Array.getLength(values)) {
                Object expanded=Array.newInstance(turrets.getType().getComponentType(),count);
                System.arraycopy(values,0,expanded,0,Array.getLength(values));
                turrets.set(definition,expanded);
                values=expanded;
            }
            for (int i=0;i<count;++i) if (Array.get(values,i)==null)
                Array.set(values,i,ReferenceUnits.UNSAFE.allocateInstance(turrets.getType().getComponentType()));
        }
    }

    void attachmentSwitch(Scanner in, String field) throws Exception {
        Object parent = world.reference(in.nextInt());
        List<?> slots = (List<?>) ReferenceUnits.get(ReferenceUnits.get(parent, "x"), "aA");
        if (in.nextInt() != slots.size()) {
            throw new IllegalArgumentException("Attachment slot count mismatch");
        }
        for (Object slot : slots) {
            ReferenceUnits.set(slot, field, in.nextInt() != 0);
        }
    }

    @SuppressWarnings("unchecked")
    void attachCreated(Scanner in) throws Exception {
        Object parent = world.reference(in.nextInt());
        List<?> slots = (List<?>) ReferenceUnits.get(ReferenceUnits.get(parent, "x"), "aA");
        if (in.nextInt() != slots.size()) {
            throw new IllegalArgumentException("Created slot count mismatch");
        }
        String pkg = ref.prefix + "game.units.custom.";
        Class<?> component = Class.forName(pkg + "b.m");
        Class<?> entry = Class.forName(pkg + (ref.apk ? "cj" : "bq"));
        Class<?> type = Class.forName(pkg + "v");
        Class<?> factory = ReferenceUnits.field(type, "d").getType();
        Class<?> spawn = ReferenceUnits.field(attachmentSlotType, "w").getType();
        for (Class<?> cls : new Class<?>[]{component, entry, type, factory, spawn}) {
            ReferenceMath.verifySource(cls, world.referenceJar);
        }
        for (Object slot : slots) {
            Object child = world.reference(in.nextInt());
            if (child == null) {
                ReferenceUnits.set(slot, "w", null);
                continue;
            }
            // 只提供已登记的子单位实例。原版负责创建顺序、挂载、队伍变化和组件更新。
            Object unit = type.getConstructor().newInstance();
            ReferenceUnits.set(unit, "d", Proxy.newProxyInstance(factory.getClassLoader(), new Class<?>[]{factory},
                (proxy, method, args) -> {
                    if (method.getName().equals("a") && method.getParameterCount() == 0) {
                        return child;
                    }
                    throw new UnsupportedOperationException(method.toString());
                }));
            Object definition = spawn.getConstructor().newInstance();
            var list = (List<Object>) ReferenceUnits.field(spawn, "a").getType().getConstructor().newInstance();
            list.add(entry.getConstructor(type).newInstance(unit));
            ReferenceUnits.set(definition, "a", list);
            ReferenceUnits.set(slot, "w", definition);
        }
        component.getMethod("a", customType).invoke(ReferenceUnits.field(component, "a").get(null), parent);
    }

    @SuppressWarnings("unchecked")
    void cargo(Scanner in) throws Exception {
        Object u=world.reference(in.nextInt()); int count=in.nextInt();
        List<Object> members=(List<Object>)ReferenceUnits.get(u,"B");
        members.clear();
        for (int i=0;i<count;++i) members.add(world.reference(in.nextInt()));
        includeCargo=true;
    }

    Object tags(Scanner in,int count) throws Exception {
        if (count==0) return null;
        var names=new StringJoiner(",");
        for (int i=0;i<count;++i) names.add("tag"+Integer.parseUnsignedInt(in.next(),16));
        return Class.forName(ref.prefix+"game.units.custom.g").getMethod("a",String.class)
            .invoke(null,names.toString());
    }

    @SuppressWarnings("unchecked")
    void transportRules(Scanner in) throws Exception {
        Object u=world.reference(in.nextInt()), definition=ReferenceUnits.get(u,"x");
        int[] rules=ReferenceUnits.read(in,6);
        ReferenceUnits.set(definition,"eM",rules[0]);
        ReferenceUnits.set(definition,"eZ",rules[1]);
        ReferenceUnits.set(definition,"eO",(rules[2]&1)!=0);
        ReferenceUnits.set(u,"n",(rules[2]&2)!=0);
        ReferenceUnits.set(definition,"cB",(rules[2]&4)!=0);
        ReferenceUnits.set(definition,"eR",(rules[2]&8)!=0);
        ReferenceUnits.set(definition,"eS",(rules[2]&16)!=0);
        ReferenceUnits.set(definition,"cC",(rules[2]&64)!=0);
        ReferenceUnits.set(definition,"cD",(rules[2]&128)!=0);
        ReferenceUnits.set(definition,"eX",(rules[2]&256)!=0);
        if ((rules[2]&32)!=0) throw new IllegalArgumentException("Special unit required");
        List<Object> allowed=(List<Object>)ReferenceUnits.get(definition,"eQ");
        allowed.clear();
        Object[] types=ReferenceUnits.field(definition.getClass(),"fh").getType().getEnumConstants();
        for (int i=0;i<types.length;++i) if ((rules[3]&(1<<i))!=0) allowed.add(types[i]);
        ReferenceUnits.set(u,ref.apk ? "ef":"ed",tags(in,rules[4]));
        ReferenceUnits.set(definition,"eP",tags(in,rules[5]));
    }

    Object eventKind(int kind) throws Exception {
        String name=switch(kind) { case 1 -> "destroyed"; case 2 -> "attachmentRemoved";
            case 3 -> "newMessage"; case 4 -> "transportUnloadedOrRemovedUnit"; case 5 -> "leftTransport";
            case 6 -> "transportingNewUnit"; case 7 -> "enteredTransport"; case 8 -> "teamChanged";
            case 9 -> "killedAnyUnit";
            default -> throw new IllegalArgumentException("Unknown event"); };
        for (Object value:Class.forName(ref.prefix+"game.units.custom.af").getEnumConstants())
            if (((Enum<?>)value).name().equals(name)) return value;
        throw new IllegalArgumentException(name);
    }

    @SuppressWarnings("unchecked")
    void events(Scanner in) throws Exception {
        Object u=world.reference(in.nextInt()); int[] state=ReferenceUnits.read(in,3);
        if (!customType.isInstance(u)) throw new IllegalArgumentException("Custom unit required");
        Object definition=ReferenceUnits.get(u,"x");
        if (eventTypes.containsKey(u) && eventTypes.get(u)!=state[0]) {
            // 只更换类型身份；真实动作执行器据此跳过旧定义已排队的事件。
            Object replacement=ReferenceUnits.UNSAFE.allocateInstance(definition.getClass());
            for (Field f:definition.getClass().getDeclaredFields()) if (!Modifier.isStatic(f.getModifiers())) {
                f.setAccessible(true); f.set(replacement,f.get(definition));
            }
            definition=replacement; ReferenceUnits.set(u,"x",definition);
        }
        eventTypes.put(u,state[0]);
        ReferenceUnits.set(u,ref.apk ? "cD":"cB",Float.intBitsToFloat(state[1]));
        Object list=ReferenceUnits.field(definition.getClass(),"gq").getType().getConstructor().newInstance();
        ReferenceUnits.set(definition,"gq",list);
        Class<?> dataType=Class.forName(ref.prefix+"game.units.custom.a.d");
        Class<?> actionType=Class.forName(ref.prefix+"game.units.custom.a.g");
        Class<?> listenerType=Class.forName(ref.prefix+"game.units.custom.ae");
        for (Class<?> type:new Class<?>[]{dataType,actionType,listenerType}) ReferenceMath.verifySource(type,world.referenceJar);
        for (int i=0;i<state[2];++i) {
            int[] fields=ReferenceUnits.read(in,5);
            Object data=dataType.getConstructor().newInstance();
            ReferenceUnits.set(data,"b","event_"+i);
            ReferenceUnits.set(data,"q",ReferenceUnits.field(dataType,"q").getType().getConstructor().newInstance());
            if ((fields[1]&1)!=0) ReferenceUnits.set(data,"ad",Float.intBitsToFloat(fields[4]));
            if (fields[3]!=0) {
                Class<?> messageType=Class.forName(ref.prefix+"game.units.custom.a.a.i");
                ReferenceMath.verifySource(messageType,world.referenceJar);
                Object message=messageType.getConstructor().newInstance();
                String reference=fields[3]==1 ? "SelfUnitReference":"EventSourceReference";
                Class<?> referenceType=Class.forName(ref.prefix+"game.units.custom.logicBooleans.UnitReference$"+reference);
                ReferenceMath.verifySource(referenceType,world.referenceJar);
                ReferenceUnits.set(message,"b",referenceType.getConstructor().newInstance());
                ((List<Object>)ReferenceUnits.get(data,"ac")).add(message);
            }
            Object command=actionType.getConstructor(dataType,Class.forName(ref.prefix+"game.units.custom.v")).newInstance(data,null);
            Object listener=listenerType.getConstructor().newInstance();
            ReferenceUnits.set(listener,"a",eventKind(fields[0])); ReferenceUnits.set(listener,"b",command);
            ReferenceUnits.set(listener,"c",definition); ReferenceUnits.set(listener,"e",fields[2]);
            ((List<Object>)list).add(listener);
            int[] encoded={state[0],i,fields[0],fields[1],fields[2],fields[3],fields[4]};
            eventListeners.put(listener,encoded);
        }
        includeEvents=true;
    }

    void emit(Scanner in) throws Exception {
        Object u=world.reference(in.nextInt()),event=eventKind(in.nextInt()),source=world.reference(in.nextInt());
        customType.getMethod("a",event.getClass(),ref.unitBase,Class.forName(ref.prefix+"game.units.custom.h"),
            Class.forName(ref.prefix+"game.units.custom.logicBooleans.VariableScope")).invoke(u,event,source,null,null);
    }

    void processEvents() throws Exception {
        if (ref.apk) customType.getMethod("dc").invoke(null);
        else customType.getMethod("a",float.class,int.class).invoke(null,0f,0);
    }

    Object baseValue(Object u,String name) throws Exception {
        return ReferenceUnits.field(ref.orderable.isInstance(u) ? ref.orderable:ref.unitBase,name).get(u);
    }

    Object worldValue(Object u,String name) throws Exception {
        return baseValue(u,world.fieldName(u,name));
    }

    void time(int ms) throws Exception { world.time=ms; world.set(ref.engine,"by",ms); }

    void emptyViewport() throws Exception {
        // 真实禁音和空视口让纯表现路径退出，保留受击、统计和移除入口。
        for (String field:(ref.apk ? "bJ bN bO":"bM bQ bR").split(" "))
            ReferenceUnits.set(ref.engine,field,ReferenceUnits.UNSAFE.allocateInstance(
                ReferenceUnits.field(ref.engineBase,field).getType()));
        for (String field : ref.apk ? List.of("cM", "cJ") : List.of("cP", "cM")) {
            ReferenceUnits.set(ref.engine, field, Class.forName("android.graphics.RectF").getConstructor().newInstance());
        }
    }

    void layers(Scanner in) throws Exception {
        mapCells=in.nextInt();
        if (ref.apk) emptyViewport();
        Object map=world.get(ref.engine,"bL");
        int width=((Number)ReferenceUnits.get(map,ref.apk ? "D":"C")).intValue();
        int height=((Number)ReferenceUnits.get(map,ref.apk ? "E":"D")).intValue();
        if (mapCells!=width*height) throw new IllegalArgumentException("Map size");
        for (int type=0;type<8;++type) world.layer(type,ReferenceUnits.read(in,mapCells));
        Object array=world.get(world.pathEngine,"v");
        for (int type=0;type<8;++type) {
            Object layer=Array.get(array,type);
            ReferenceUnits.set(layer,"q",world.pathEngine);
            ReferenceUnits.set(layer,"b",width); ReferenceUnits.set(layer,"c",height);
            ReferenceUnits.set(layer,"n",Class.forName("android.graphics.Point").getConstructor().newInstance());
        }
        for (var pair:Map.of("y",1,"A",4,"C",5,"D",6,"E",7).entrySet())
            ReferenceUnits.set(world.pathEngine,pair.getKey(),Array.get(array,pair.getValue()));
    }

    void tiles(Scanner in) throws Exception {
        Object map=world.get(ref.engine,"bL");
        int width=((Number)ReferenceUnits.get(map,ref.apk ? "D":"C")).intValue();
        int height=((Number)ReferenceUnits.get(map,ref.apk ? "E":"D")).intValue();
        mapCells=in.nextInt();
        if (mapCells!=width*height) throw new IllegalArgumentException("Tile count");
        var bytes=new ByteArrayOutputStream();
        try (var data=new DataOutputStream(bytes)) {
            data.writeInt(width); data.writeInt(height);
            for (int i=0;i<mapCells*6;++i) data.writeByte(in.nextInt());
        }
        // 复用真实地图/代价构造夹具，并共享当前引擎 singleton。
        var mapper=new ReferenceMap(ref,world.referenceJar);
        mapper.run(new DataInputStream(new ByteArrayInputStream(bytes.toByteArray())),
            new DataOutputStream(OutputStream.nullOutputStream()),false);
        world.pathEngine=mapper.path;
        ReferenceUnits.set(ref.engine,ref.apk ? "bR":"bU",world.pathEngine);
        Object costs=ReferenceUnits.get(world.pathEngine,"v");
        for (var pair:Map.of("y",1,"z",2,"A",4,"C",5,"D",6,"E",7).entrySet())
            ReferenceUnits.set(world.pathEngine,pair.getKey(),Array.get(costs,pair.getValue()));
    }

    void fall(Scanner in) throws Exception {
        Object u=world.reference(in.nextInt()), definition=ReferenceUnits.get(u,"x");
        int[] state=ReferenceUnits.read(in,6), motion=ReferenceUnits.read(in,21);
        for (int i:new int[]{0,1,2,3,6,7,9})
            ReferenceUnits.set(u,ref.motionFields[i],Float.intBitsToFloat(motion[i]));
        ReferenceUnits.set(u,"j",1f);
        ReferenceUnits.set(ReferenceUnits.get(u,"y"),"j",Float.intBitsToFloat(motion[10]));
        ReferenceUnits.set(definition,"dX",motion[18]!=0);
        ReferenceUnits.set(definition,"dY",motion[19]!=0);
        ReferenceUnits.set(u,"g",in.nextInt()==0);
        ReferenceUnits.set(u,"f",Float.intBitsToFloat(state[0]));
        ReferenceUnits.set(definition,"dW",Float.intBitsToFloat(state[1]));
        ReferenceUnits.field(ref.orderable,"b").setFloat(u,Float.intBitsToFloat(state[2]));
        Field wreck=ReferenceUnits.field(definition.getClass(),"an");
        wreck.set(definition,state[3]!=0 ? ReferenceUnits.UNSAFE.allocateInstance(wreck.getType()):null);
        ReferenceUnits.set(u,"k",state[4]!=0); ReferenceUnits.set(u,"l",state[5]!=0);
        falling.add(u); includeTransforms=true;
    }

    void step(float delta) throws Exception {
        time((int)((float)world.time+delta*16.666666f));
        world.set(ref.engine,"bx",++world.tick);
        for (Object u:new ArrayList<>(objects)) {
            if ((Boolean)ReferenceUnits.get(u,ref.apk ? "el":"ej")) continue;
            ref.unitBase.getMethod("a",float.class).invoke(u,delta);
        }
        // 工厂和建造者在单位更新中登记新对象，原版在碰撞前执行新增对象的第一次更新。
        if (includeProduction) {
            // 清理占地内的残骸会缩短列表，按对象身份识别新单位。
            for (Object child : new ArrayList<>(objects)) {
                if (world.ids.containsKey(child)) continue;
                int id = ((Number)baseValue(child, ref.apk ? "ej" : "eh")).intValue();
                if (world.objects.putIfAbsent(id, child) != null) {
                    throw new IllegalStateException("Duplicate production ID");
                }
                world.ids.put(child, id);
                created.add(child);
                if (includePlacement) {
                    Object type = ref.unitBase.getMethod(ref.apk ? "q" : "r").invoke(child);
                    int kind = buildTypes.indexOf(type) + 1;
                    if (kind != 0) producers.put(child, kind);
                }
                ref.unitBase.getMethod("a", float.class).invoke(child, delta);
            }
        }
        // 独立的武器场景按发射顺序更新弹体，含本帧回调刚加入的弹体。
        for (Iterator<Shot> it=shots.iterator();it.hasNext();) {
            Object shot=it.next().projectile();
            projectile.getMethod("a",float.class).invoke(shot,delta);
            if ((Boolean)ReferenceUnits.get(shot,ref.apk ? "el":"ej")) it.remove();
        }
        world.index.getClass().getMethod("a").invoke(world.index);
        world.dispatch.invoke(null,delta);
        if (customType != null) processEvents();
        for (int id:accounts) teamBase.getMethod("a",float.class).invoke(world.teams.get(id),delta);
    }

    void footprint(Scanner in) throws Exception {
        Object u=world.reference(in.nextInt());
        int[] anchor=ReferenceUnits.read(in,2);
        if (producers.containsKey(u)) {
            float x=(float)ref.unitBase.getMethod(ref.apk ? "cB" : "cZ").invoke(u);
            float y=(float)ref.unitBase.getMethod(ref.apk ? "cC" : "da").invoke(u);
            if (x!=Float.intBitsToFloat(anchor[0]) || y!=Float.intBitsToFloat(anchor[1]))
                throw new IllegalArgumentException("Building anchor mismatch");
        } else {
            ReferenceUnits.set(u,"anchorX",Float.intBitsToFloat(anchor[0]));
            ReferenceUnits.set(u,"anchorY",Float.intBitsToFloat(anchor[1]));
        }
        Class<?> rect=Class.forName("android.graphics.Rect");
        for (String name:new String[]{"n","o"}) {
            Object r=rect.getConstructor().newInstance();
            String[] fields=ref.apk ? new String[]{"left","top","right","bottom"}:new String[]{"a","b","c","d"};
            for (String f:fields) ReferenceUnits.set(r,f,in.nextInt());
            ReferenceUnits.set(u,name,r);
        }
    }

    void buildings(Scanner in) throws Exception {
        Object target=world.reference(in.nextInt());
        world.pathEngine.getClass().getMethod("a",ref.orderable).invoke(world.pathEngine,target);
        if (target==null) {
            // 全量重建还包含地图初始化时的水面净空；单建筑通知保持原版四层范围。
            Object water=Array.get(world.get(world.pathEngine,"v"),4);
            Method rebuild=water.getClass().getDeclaredMethod("a",ref.orderable);
            rebuild.setAccessible(true);
            rebuild.invoke(water,(Object)null);
        }
    }

    void targets(Scanner in) throws Exception {
        Object u=world.reference(in.nextInt()),target=world.reference(in.nextInt());
        int active=in.nextInt(),stored=in.nextInt();
        ReferenceUnits.set(u,ref.apk ? "T":"R",target);
        if (customType!=null && customType.isInstance(u)) {
            Object definition=ReferenceUnits.get(u,"x");
            Field turrets=ReferenceUnits.field(definition.getClass(),"fQ");
            turrets.set(definition,Array.newInstance(turrets.getType().getComponentType(),active));
        } else ReferenceUnits.set(u,"activeTurrets",active);
        Field field=ReferenceUnits.field(ref.unitBase,ref.apk ? "cN":"cL");
        Class<?> type=field.getType().getComponentType();
        Object[] previous=(Object[])field.get(u);
        Object array=stored==0 ? null:Array.newInstance(type,stored);
        for (int i=0;i<stored;++i) {
            // targets 只替换引用，重建整个槽会抹掉前一帧的角度、装填、预热与偏移。
            Object turret=previous!=null && i<previous.length && previous[i]!=null ? previous[i]:type.getConstructor().newInstance();
            ReferenceUnits.set(turret,"j",world.reference(in.nextInt()));
            Array.set(array,i,turret);
        }
        field.set(u,array);
        includeTargets=true;
    }

    void turretRuntime(Scanner in) throws Exception {
        Object unit=world.reference(in.nextInt());
        int count=in.nextInt();
        Object[] slots=(Object[])ReferenceUnits.get(unit,ref.apk ? "cN":"cL");
        if (count<=0 || slots==null || count!=(int)ReferenceUnits.get(unit,"activeTurrets") || count>slots.length)
            throw new IllegalArgumentException("Missing turret slots");
        int[] states=ReferenceUnits.read(in,7*count);
        int[] runtime=ReferenceUnits.read(in,13*count);
        String[] names={"slotSpeed","slotAcceleration","slotDeceleration","slotTolerance","slotReload",
                        "slotRecoil","slotOut","slotReturn"};
        float[][] parameters=new float[names.length][count];
        int[] links=new int[count];
        boolean[] idle=new boolean[count];
        for (int i=0;i<count;++i) {
            int s=i*7, r=i*13;
            Object slot=slots[i];
            ReferenceUnits.set(slot,"a",Float.intBitsToFloat(states[s]));
            ReferenceUnits.set(slot,"c",Float.intBitsToFloat(states[s+1]));
            for (int j=0;j<3;++j) parameters[j][i]=Float.intBitsToFloat(states[s+2+j]);
            if (states[s+5]!=0 || states[s+6]!=0 || runtime[r+3]!=0)
                throw new IllegalArgumentException("Ordinary turret requires center mount and default idle angle");
            ReferenceUnits.set(slot,"b",Float.intBitsToFloat(runtime[r]));
            ReferenceUnits.set(slot,"d",Float.intBitsToFloat(runtime[r+1]));
            ReferenceUnits.set(slot,"e",Float.intBitsToFloat(runtime[r+2]));
            ReferenceUnits.set(slot,"h",Float.intBitsToFloat(runtime[r+4]));
            ReferenceUnits.set(slot,"i",Float.intBitsToFloat(runtime[r+5]));
            for (int j=3;j<names.length;++j) parameters[j][i]=Float.intBitsToFloat(runtime[r+j+3]);
            links[i]=runtime[r+11];
            idle[i]=(runtime[r+12]&1)!=0;
            ReferenceUnits.set(slot,"g",(runtime[r+12]&2)!=0);
        }
        for (int j=0;j<names.length;++j) ReferenceUnits.set(unit,names[j],parameters[j]);
        ReferenceUnits.set(unit,"slotIdle",idle);
        ReferenceUnits.set(unit,"slotParent",links);
        includeTurrets=true;
    }

    void weapons(Scanner in) throws Exception {
        Object u=world.reference(in.nextInt());
        int count=in.nextInt();
        Object[] slots=(Object[])ReferenceUnits.get(u,ref.apk ? "cN":"cL");
        if (count<=0 || count!=(int)ReferenceUnits.get(u,"activeTurrets") || slots==null || count>slots.length)
            throw new IllegalArgumentException("Missing weapon slots");
        int[] values=ReferenceUnits.read(in,count*10);
        weaponDefinitions.put(u,values);
        String[] names={"slotWarmup","slotDecay","slotExtra","slotBarrel","slotSpread"};
        float[][] params=new float[names.length][count];
        boolean[] enabled=new boolean[count], continuous=new boolean[count];
        for (int i=0;i<count;++i) {
            int start=i*10, flags=values[start+9];
            ReferenceUnits.set(slots[i],"f",Float.intBitsToFloat(values[start]));
            ReferenceUnits.set(slots[i],"m",(flags&4)!=0);
            for (int j=0;j<names.length;++j) params[j][i]=Float.intBitsToFloat(values[start+j+1]);
            enabled[i]=(flags&1)!=0;
            continuous[i]=(flags&2)!=0;
        }
        for (int i=0;i<names.length;++i) ReferenceUnits.set(u,names[i],params[i]);
        ReferenceUnits.set(u,"slotEnabled",enabled);
        ReferenceUnits.set(u,"slotContinuous",continuous);
        ReferenceUnits.set(u,"fire",(ReferenceUnits.Fire)this::fire);
        if (weaponDefinitions.size()==1) {
            emptyViewport();
            Field stats=ReferenceUnits.field(ref.engineBase,ref.apk ? "bV":"bY");
            Object manager=stats.getType().getConstructor().newInstance();
            manager.getClass().getMethod("a").invoke(manager);
            stats.set(ref.engine,manager);
        }
        includeWeapons=true;
    }

    void fire(Object source,Object target,int slot) throws Exception {
        // 只替代抽象的类型发射回调。实际炮口、偏移、弹体更新和受击都由参考库执行。
        Object muzzle=ref.orderable.getMethod(ref.apk ? "z":"E",int.class).invoke(source,slot);
        Object aim=ref.orderable.getMethod(ref.apk ? "F":"K",int.class).invoke(source,slot);
        Object shot=projectile.getConstructor(boolean.class).newInstance(true);
        ReferenceUnits.set(shot,"j",source);
        ReferenceUnits.set(shot,"l",target);
        ReferenceUnits.set(shot,projectileFields[0],ReferenceUnits.get(muzzle,ref.apk ? "x":"a"));
        ReferenceUnits.set(shot,projectileFields[1],ReferenceUnits.get(muzzle,ref.apk ? "y":"b"));
        ReferenceUnits.set(shot,"K",ReferenceUnits.get(aim,ref.apk ? "x":"a"));
        ReferenceUnits.set(shot,"L",ReferenceUnits.get(aim,ref.apk ? "y":"b"));
        int[] values=weaponDefinitions.get(source);
        int start=slot*10+6;
        int[] ammo=ammoDefinitions.get(source);
        int[] area=areaDefinitions.get(source);
        // 为发射物独立创建类型，避免范围或重选参数写入全局默认弹种。
        if (ammo!=null || area!=null) {
            ReferenceUnits.set(shot,"g",ReferenceUnits.field(projectile,"g").getType().getConstructor().newInstance());
        }
        if (ammo!=null) {
            int pos=slot*13, mask=ammo[pos], flags=ammo[pos+1];
            if ((flags&1)!=0 && (mask==0 || (mask&targetClasses.get(target))!=0)) {
                values=ammo;
                start=pos+2;
                if ((flags&2)!=0) for (int axis=0;axis<2;++axis)
                    ReferenceUnits.set(shot,projectileFields[axis],ReferenceUnits.get(source,projectileFields[axis]));
                if ((flags&4)!=0) {
                    ReferenceUnits.set(shot,"K",0f);
                    ReferenceUnits.set(shot,"L",0f);
                }
                Object type=ReferenceUnits.get(shot,"g");
                String[] names={"r","s","aI","aJ","aL"};
                for (int i=0;i<names.length;++i) ReferenceUnits.set(shot,names[i],Float.intBitsToFloat(ammo[pos+5+i]));
                ReferenceUnits.set(type,"ax",Float.intBitsToFloat(ammo[pos+10]));
                ReferenceUnits.set(type,"ay",Float.intBitsToFloat(ammo[pos+11]));
                ReferenceUnits.set(shot,"aH",(ammo[pos+12]&1)!=0);
                ReferenceUnits.set(shot,"aG",(ammo[pos+12]&2)!=0);
            }
        }
        ReferenceUnits.set(shot,"t",Float.intBitsToFloat(values[start]));
        ReferenceUnits.set(shot,"h",Float.intBitsToFloat(values[start+1]));
        ReferenceUnits.set(shot,"U",Float.intBitsToFloat(values[start+2]));
        if (area!=null) {
            Object type=ReferenceUnits.get(shot,"g");
            int pos=slot*5, flags=area[pos+4];
            float duration=Float.intBitsToFloat(area[pos+3]);
            ReferenceUnits.set(shot,"Y",Float.intBitsToFloat(area[pos]));
            ReferenceUnits.set(shot,"Z",Float.intBitsToFloat(area[pos+1]));
            ReferenceUnits.set(type,"j",Float.intBitsToFloat(area[pos+2]));
            ReferenceUnits.set(shot,"W",duration);
            ReferenceUnits.set(shot,"X",duration);
            ReferenceUnits.set(shot,"aa",(flags&3)==0);
            ReferenceUnits.set(shot,"ab",(flags&2)!=0);
            ReferenceUnits.set(shot,"ac",(flags&4)!=0);
            ReferenceUnits.set(shot,"ad",(flags&8)!=0);
            ReferenceUnits.set(shot,"ae",(flags&(8|256))==0);
            ReferenceUnits.set(type,"h",(flags&16)!=0);
            ReferenceUnits.set(type,"g",(flags&32)!=0);
            ReferenceUnits.set(shot,"ao",duration>0 && (flags&64)==0);
            ReferenceUnits.set(shot,"af",(flags&128)!=0);
            ReferenceUnits.set(shot,"A",(flags&512)!=0);
        }
        shots.add(new Shot(shot,slot,values==ammo));
    }

    void dumpArea(PrintWriter out,Object shot) throws Exception {
        Object type=ReferenceUnits.get(shot,"g");
        for (String field:new String[]{"Y","Z"}) ReferenceUnits.bits(out,ReferenceUnits.get(shot,field));
        ReferenceUnits.bits(out,ReferenceUnits.get(type,"j"));
        float duration=(float)ReferenceUnits.get(shot,"X");
        ReferenceUnits.bits(out,duration);
        int flags=0;
        if (!(boolean)ReferenceUnits.get(shot,"aa")) flags|=(boolean)ReferenceUnits.get(shot,"ab") ? 2 : 1;
        if ((boolean)ReferenceUnits.get(shot,"ac")) flags|=4;
        if (!(boolean)ReferenceUnits.get(shot,"ae")) flags|=(boolean)ReferenceUnits.get(shot,"ad") ? 8 : 256;
        if ((boolean)ReferenceUnits.get(type,"h")) flags|=16;
        if ((boolean)ReferenceUnits.get(type,"g")) flags|=32;
        if (duration>0 && !(boolean)ReferenceUnits.get(shot,"ao")) flags|=64;
        if ((boolean)ReferenceUnits.get(shot,"af")) flags|=128;
        if ((boolean)ReferenceUnits.get(shot,"A")) flags|=512;
        ReferenceUnits.bits(out,flags);
        for (String field:new String[]{"W","bn","aV","aW","aX"}) ReferenceUnits.bits(out,ReferenceUnits.get(shot,field));
        List<?> hits=(List<?>)ReferenceUnits.get(shot,"ap");
        ReferenceUnits.bits(out,hits==null ? 0 : hits.size());
        if (hits!=null) for (Object hit:hits) ReferenceUnits.bits(out,world.id(hit));
    }

    void dump(PrintWriter out) throws Exception {
        if (includeTransforms || includeTeams) world.index.getClass().getMethod("a").invoke(world.index);
        ReferenceUnits.bits(out,world.time);
        ReferenceUnits.bits(out,world.units.size());
        for (Object u:world.units) ReferenceUnits.bits(out,world.id(u));
        ReferenceUnits.bits(out,objects.size());
        for (Object u:objects) ReferenceUnits.bits(out,world.id(u));
        for (Object u:created) {
            boolean orderable=ref.orderable.isInstance(u);
            ReferenceUnits.bits(out,world.id(u));
            for (int i=0;i<9;++i) ReferenceUnits.bits(out,ReferenceUnits.get(u,healthFields[i]));
            ReferenceUnits.bits(out,world.id(ReferenceUnits.get(u,healthFields[9])));
            ReferenceUnits.bits(out,ReferenceUnits.get(u,healthFields[10]));
            long death=(Long)ReferenceUnits.get(u,ref.apk ? "bY":"bW");
            ReferenceUnits.bits(out,(int)death); ReferenceUnits.bits(out,(int)(death>>>32));
            for (Object value:new Object[]{world.units.contains(u),objects.contains(u),
                    ReferenceUnits.get(u,ref.apk ? "el":"ej"),ReferenceUnits.get(u,ref.apk ? "ca":"bY"),
                    worldValue(u,"bT"),worldValue(u,"dl"),worldValue(u,"dm"),worldValue(u,"dn"),
                    orderable ? worldValue(u,ref.apk ? "O":"f"):0,orderable ? world.id(worldValue(u,"ad")):0,
                    orderable ? worldValue(u,"ae"):0,orderable ? worldValue(u,"c"):0})
                ReferenceUnits.bits(out,world.raw(value));
            String formation=ref.apk ? "ae ah al aj ap am an ao aq d e Z":"ac af aj ah an ak al am ao d e X";
            for (String name:formation.split(" ")) ReferenceUnits.bits(out,orderable ? world.raw(baseValue(u,name)):0);
            for (Object value:new Object[]{orderable ? world.get(u,"W"):0,orderable ? world.get(u,ref.apk ? "ay":"aw"):0,
                    orderable && world.get(u,ref.apk ? "aW":"aU")!=null,orderable ? world.get(u,"aI"):0})
                ReferenceUnits.bits(out,world.raw(value));
            if (includeTeams) ReferenceUnits.bits(out,ReferenceUnits.get(world.get(u,"bX"),ref.apk ? "l":"k"));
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
            ReferenceUnits.bits(out,ref.unitBase.getMethod(ref.apk ? "aU":"bl").invoke(u));
            ReferenceUnits.bits(out,stored);
            for (int i=0;i<stored;++i)
                ReferenceUnits.bits(out,world.id(ReferenceUnits.get(Array.get(array,i),"j")));
        }
        if (includeTurrets) for (Object u:created) {
            int count=(int)ReferenceUnits.get(u,"activeTurrets");
            ReferenceUnits.bits(out,count);
            Object[] slots=(Object[])ReferenceUnits.get(u,ref.apk ? "cN":"cL");
            for (int i=0;i<count;++i) for (String field:new String[]{"a","b","c","d","e","g","h","i"})
                ReferenceUnits.bits(out,ReferenceUnits.get(slots[i],field));
        }
        if (includeWeapons) {
            ReferenceUnits.bits(out,ReferenceUnits.get(ref.engine,ref.apk ? "bG":"bJ"));
            for (Object u:created) {
                for (String field:combatFields) ReferenceUnits.bits(out,ReferenceUnits.get(u,field));
                int count=weaponDefinitions.containsKey(u) ? (int)ReferenceUnits.get(u,"activeTurrets"):0;
                ReferenceUnits.bits(out,count);
                Object[] slots=(Object[])ReferenceUnits.get(u,ref.apk ? "cN":"cL");
                for (int i=0;i<count;++i) {
                    ReferenceUnits.bits(out,ReferenceUnits.get(slots[i],"f"));
                    ReferenceUnits.bits(out,ReferenceUnits.get(slots[i],"m"));
                }
            }
            ReferenceUnits.bits(out,shots.size());
            for (Shot item:shots) {
                Object shot=item.projectile();
                ReferenceUnits.bits(out,world.id(ReferenceUnits.get(shot,"j")));
                ReferenceUnits.bits(out,world.id(ReferenceUnits.get(shot,"l")));
                ReferenceUnits.bits(out,item.slot());
                for (String field:projectileFields) ReferenceUnits.bits(out,ReferenceUnits.get(shot,field));
                if (!ammoDefinitions.isEmpty()) {
                    Object type=ReferenceUnits.get(shot,"g");
                    if (!item.specialAmmo()) {
                        // 直射弹没有附加飞行状态。
                        for (int i=0;i<8;++i) ReferenceUnits.bits(out,0);
                    } else {
                        for (String field:new String[]{"r","s","aI","aJ","aL"}) ReferenceUnits.bits(out,ReferenceUnits.get(shot,field));
                        ReferenceUnits.bits(out,ReferenceUnits.get(type,"ax"));
                        ReferenceUnits.bits(out,ReferenceUnits.get(type,"ay"));
                        int flags=(boolean)ReferenceUnits.get(shot,"aH") ? 1:0;
                        if ((boolean)ReferenceUnits.get(shot,"aG")) flags|=2;
                        if ((boolean)ReferenceUnits.get(shot,"aK")) flags|=4;
                        ReferenceUnits.bits(out,flags);
                    }
                }
                if (!areaDefinitions.isEmpty()) dumpArea(out,shot);
            }
        }
        if (includeAttachments) for (Object u:created) {
            Object slot=baseValue(u,ref.apk ? "cR":"cP");
            boolean custom=customType!=null && customType.isInstance(u);
            List<?> definitions=custom ? (List<?>)ReferenceUnits.get(ReferenceUnits.get(u,"x"),"aA"):List.of();
            List<?> attached=custom ? (List<?>)ReferenceUnits.get(u,"C"):null;
            ReferenceUnits.bits(out,world.id(baseValue(u,ref.apk ? "cQ":"cO")));
            ReferenceUnits.bits(out,slot==null ? -1:((Number)ReferenceUnits.get(slot,"a")).intValue());
            ReferenceUnits.bits(out,baseValue(u,ref.apk ? "cS":"cQ"));
            ReferenceUnits.bits(out,definitions.size());
            ReferenceUnits.bits(out,attached==null ? 0:attached.size());
            ReferenceUnits.bits(out,custom ? ReferenceUnits.get(u,"D"):0f);
            ReferenceUnits.bits(out,!custom || !(Boolean)ReferenceUnits.get(ReferenceUnits.get(u,"x"),"eC"));
            for (int i=0;i<definitions.size();++i) {
                ReferenceUnits.bits(out,attached!=null && i<attached.size() ? world.id(attached.get(i)):0);
                ReferenceUnits.bits(out,ReferenceUnits.get(definitions.get(i),"v"));
            }
        }
        if (includeTransforms) for (Object u:created) {
            String[] fields=ref.apk ? new String[]{"eq","er","es","ci","ck"}:new String[]{"eo","ep","eq","cg","ci"};
            for (String field:fields) ReferenceUnits.bits(out,ReferenceUnits.get(u,field));
        }
        if (includeTargetTimers) for (Object u:created) {
            ReferenceUnits.bits(out,worldValue(u,ref.apk ? "U":"S"));
            ReferenceUnits.bits(out,worldValue(u,ref.apk ? "V":"T"));
        }
        if (includeTransport) for (Object u:created) {
            Object parent=world.get(u,"cN");
            ReferenceUnits.bits(out,world.id(parent));
        }
        if (includeBuild) {
            for (Object u : created) {
                ReferenceUnits.bits(out, baseValue(u, ref.apk ? "cp" : "cn"));
            }
        }
        if (includeCargo) for (Object u:created) {
            List<?> members=customType.isInstance(u) ? (List<?>)ReferenceUnits.get(u,"B"):List.of();
            ReferenceUnits.bits(out,members.size());
            for (Object member:members) ReferenceUnits.bits(out,world.id(member));
        }
        if (includeUnload) for (Object u:created) {
            int carrier=world.id(baseValue(u,ref.apk?"bT":"bR"));
            ReferenceUnits.bits(out,carrier);
            ReferenceUnits.bits(out,world.raw(baseValue(u,ref.apk?"bU":"bS")));
            ReferenceUnits.bits(out,world.id(world.get(u,"bQ")));
        }
        if (!falling.isEmpty()) for (Object u:created) {
            ReferenceUnits.bits(out,falling.contains(u));
            if (!falling.contains(u)) continue;
            Object definition=ReferenceUnits.get(u,"x");
            for (Object value:new Object[]{ReferenceUnits.get(u,"f"),ReferenceUnits.get(definition,"dW"),
                    ReferenceUnits.field(ref.orderable,"b").get(u),ReferenceUnits.get(definition,"an")!=null,
                    ReferenceUnits.get(u,"k"),ReferenceUnits.get(u,"l")}) ReferenceUnits.bits(out,value);
        }
        if (includeEvents) {
            for (Object u:created) {
                boolean custom=customType.isInstance(u);
                List<?> listeners=custom ? (List<?>)ReferenceUnits.get(ReferenceUnits.get(u,"x"),"gq"):List.of();
                ReferenceUnits.bits(out,eventTypes.getOrDefault(u,0));
                ReferenceUnits.bits(out,custom ? ReferenceUnits.get(u,ref.apk ? "cD":"cB"):0f);
                ReferenceUnits.bits(out,listeners.size());
                for (Object listener:listeners) {
                    int[] encoded=eventListeners.get(listener);
                    for (int i=2;i<encoded.length;++i) ReferenceUnits.bits(out,encoded[i]);
                }
            }
            List<?> queue=(List<?>)ReferenceUnits.field(customType,ref.apk ? "dY":"dW").get(null);
            ReferenceUnits.bits(out,queue.size());
            for (Object queued:queue) {
                ReferenceUnits.bits(out,world.id(ReferenceUnits.get(queued,"b")));
                ReferenceUnits.bits(out,world.id(ReferenceUnits.get(queued,"c")));
                for (int value:eventListeners.get(ReferenceUnits.get(queued,"a"))) ReferenceUnits.bits(out,value);
            }
        }
        if (mapCells!=0) for (int type=0;type<8;++type) {
            Object layer=Array.get(world.get(world.pathEngine,"v"),type);
            for (int i=0;i<mapCells;++i) {
                int value=0,shift=0;
                for (String field:new String[]{"d","e","f","j"}) {
                    byte[] bytes=(byte[])ReferenceUnits.get(layer,field);
                    value|=((bytes==null ? -1:bytes[i])&255)<<shift; shift+=8;
                }
                ReferenceUnits.bits(out,value);
            }
        }
        if (!accounts.isEmpty()) {
            Object net=ReferenceUnits.get(ref.engine,ref.apk ? "bU":"bX");
            ReferenceUnits.bits(out,ReferenceUnits.get(ReferenceUnits.get(net,ref.apk ? "aA":"ay"),"h"));
            ReferenceUnits.bits(out,accounts.size());
            for (int id:accounts) {
                Object team=world.teams.get(id);
                ReferenceUnits.bits(out,id);
                for (String field:(ref.apk ? "p q":"o p").split(" ")) {
                    long raw=Double.doubleToRawLongBits((double)ReferenceUnits.get(team,field));
                    ReferenceUnits.bits(out,(int)raw);
                    ReferenceUnits.bits(out,(int)(raw>>>32));
                }
                ReferenceUnits.bits(out,ReferenceUnits.get(team,ref.apk ? "r":"q"));
                ReferenceUnits.bits(out,ReferenceUnits.get(team,ref.apk ? "y":"x"));
            }
            for (Object u:created) {
                int kind=producers.getOrDefault(u,0);
                ReferenceUnits.bits(out,kind);
                ReferenceUnits.bits(out,switch(kind) {
                    case 1 -> ReferenceUnits.get(u,"b");
                    case 2 -> ReferenceUnits.get(u,"r");
                    case 3 -> 1;
                    default -> 0;
                });
                ReferenceUnits.bits(out,kind==0 ? 0f:ReferenceUnits.get(u,incomeTimers[kind]));
            }
        }
        if (includeUpgrades) {
            for (Object unit : created) {
                dumpUpgrade(out, unit);
            }
        }
        if (includeProduction) {
            dumpProduction(out);
        }
        if (includeRepairs) {
            dumpRepairs(out);
        }
        for (int result:commandResults) ReferenceUnits.bits(out,result);
        commandResults.clear();
        out.println();
    }

    void run(Path input,Path output) throws Exception {
        try (var in=new Scanner(input);var out=new PrintWriter(output.toFile(),StandardCharsets.UTF_8)) {
            while (in.hasNext()) {
                String op=in.next();
                switch(op) {
                    case "new" -> create(ReferenceUnits.read(in,7));
                    case "add", "custom" -> add(ReferenceUnits.read(in,38),ReferenceUnits.read(in,11),
                            in.nextInt(),in.nextInt(),op.equals("custom"),null);
                    case "producer", "placedProducer" -> add(ReferenceUnits.read(in,38),ReferenceUnits.read(in,11),0,0,false,ReferenceUnits.read(in,3));
                    case "income" -> income(world.reference(in.nextInt()),ReferenceUnits.read(in,3));
                    case "upgrade" -> {
                        includeUpgrades = true;
                        Object unit = world.reference(in.nextInt());
                        submitOrder(unit, upgradeAction(unit, in.nextInt()).get(null), in.nextInt() != 0);
                    }
                    case "unitLimit" -> unitLimit(in.nextInt(), in.nextInt());
                    case "rally", "clearRally" -> rally(world.reference(in.nextInt()), op.equals("rally") ? in : null);
                    case "produceBuilder" -> {
                        Object center = world.reference(in.nextInt());
                        List<?> actions = (List<?>)center.getClass().getMethod("N").invoke(center);
                        submitOrder(center, actions.get(1), in.nextInt() != 0);
                    }
                    case "buildCost" -> buildCost(world.reference(in.nextInt()), in.nextInt());
                    case "repair", "reclaim" -> {
                        Object builder = world.reference(in.nextInt());
                        Object target = world.reference(in.nextInt());
                        Object order = builderOrder(builder, in.nextInt() != 0);
                        boolean reclaim = op.equals("reclaim");
                        includeReclaim |= reclaim;
                        if (reclaim) includeBuild = true;
                        String method = reclaim ? (ref.apk ? "d" : "f") : "b";
                        order.getClass().getMethod(method, ref.unitBase).invoke(order, target);
                    }
                    case "build" -> build(in);
                    case "clearOrders" -> ref.orderable.getMethod(ref.apk ? "at" : "az").invoke(world.reference(in.nextInt()));
                    case "teamEconomy" -> teamEconomy(in);
                    case "incomeMultiplier" -> incomeMultiplier(Float.intBitsToFloat(ReferenceUnits.read(in,1)[0]));
                    case "credit" -> teamBase.getMethod(ref.apk ? "c":"d",float.class)
                            .invoke(world.teams.get(in.nextInt()),Float.intBitsToFloat(ReferenceUnits.read(in,1)[0]));
                    case "spend" -> spend(in.nextInt(),binary64(ReferenceUnits.read(in,2),0));
                    case "attachments" -> attachmentConfig(in);
                    case "transforms" -> attachmentTransforms(in);
                    case "attachmentTargets" -> attachmentTargets(in);
                    case "attachmentCargo" -> attachmentCargo(in);
                    case "attachmentBuild" -> { attachmentSwitch(in,"x"); includeBuild=true; }
                    case "attachmentKeepTeam" -> attachmentSwitch(in,"z");
                    case "unloadSlots" -> attachmentSwitch(in,"E");
                    case "unloadState" -> {
                        includeUnload=true;
                        if (world.pathEngine==null) {
                            Object map=world.get(ref.engine,"bL");
                            int cells=((Number)ReferenceUnits.get(map,ref.apk ? "D":"C")).intValue()
                                * ((Number)ReferenceUnits.get(map,ref.apk ? "E":"D")).intValue();
                            for (int type=0;type<8;++type) world.layer(type,new int[cells]);
                        }
                    }
                    case "teamState" -> includeTeams=true;
                    case "attachCreated" -> { attachCreated(in); includeBuild=true; }
                    case "paidBuild" -> {
                        Object u = world.reference(in.nextInt());
                        ReferenceUnits.set(u, ref.apk ? "cp" : "cn", Float.intBitsToFloat(ReferenceUnits.read(in, 1)[0]));
                        includeBuild = true;
                    }
                    case "buildProgress" -> {
                        Object u = world.reference(in.nextInt());
                        ref.unitBase.getMethod(ref.apk ? "p" : "r", float.class)
                            .invoke(u, Float.intBitsToFloat(ReferenceUnits.read(in, 1)[0]));
                    }
                    case "cargo" -> cargo(in);
                    case "transportRules" -> transportRules(in);
                    case "movement" -> {
                        Object definition=ReferenceUnits.get(world.reference(in.nextInt()),"x");
                        Field field=ReferenceUnits.field(definition.getClass(),"fh");
                        field.set(definition,field.getType().getEnumConstants()[in.nextInt()]);
                    }
                    case "cargoSlots" -> {
                        Method used=customType.getDeclaredMethod(ref.apk ? "do":"dI");
                        used.setAccessible(true);
                        commandResults.add((Integer)used.invoke(world.reference(in.nextInt())));
                    }
                    case "canLoadCargo", "tryLoadCargo" -> {
                        Object parent=world.reference(in.nextInt()), child=world.reference(in.nextInt());
                        String method=op.equals("canLoadCargo") ? (ref.apk ? "c":"d"):(ref.apk ? "d":"e");
                        boolean result=(Boolean)customType.getMethod(method,ref.unitBase,boolean.class)
                            .invoke(parent,child,in.nextInt()!=0);
                        commandResults.add(result ? 1:0);
                        includeCargo=true;
                    }
                    case "loadCargo", "removeCargo" -> {
                        Object parent=world.reference(in.nextInt()), child=world.reference(in.nextInt());
                        String method=op.equals("loadCargo") ? (ref.apk ? "t":"C"):(ref.apk ? "c":"e");
                        customType.getMethod(method,ref.unitBase).invoke(parent,child);
                        includeCargo=true;
                    }
                    case "unloadRules" -> {
                        prepareUnloadUnits();
                        includeUnload=true;
                        Object parent=world.reference(in.nextInt()), definition=ReferenceUnits.get(parent,"x");
                        int[] words=ReferenceUnits.read(in,7);
                        for (int i=0;i<6;i++) ReferenceUnits.set(definition,
                            List.of("di","dj","dk","dl","dm","dn").get(i),
                            i==4 ? words[i]!=0:Float.intBitsToFloat(words[i]));
                        Class<?> logic=Class.forName(ref.prefix+"game.units.custom.logicBooleans.LogicBoolean");
                        ReferenceUnits.set(definition,"eW",ReferenceUnits.field(logic,words[6]!=0?"trueBoolean":"falseBoolean").get(null));
                    }
                    case "unloadLast","unload" -> {
                        prepareUnloadUnits();
                        Object parent=world.reference(in.nextInt());
                        boolean last=op.equals("unloadLast");
                        Object child=last?null:world.reference(in.nextInt());
                        boolean force=in.nextInt()!=0, side=!last && in.nextInt()!=0;
                        boolean result;
                        if (!ref.apk) result=last ? (Boolean)customType.getMethod("g",boolean.class).invoke(parent,force):
                            (Boolean)customType.getMethod("a",ref.unitBase,boolean.class,boolean.class).invoke(parent,child,force,side);
                        else {
                            List<?> cargo=(List<?>)ReferenceUnits.get(parent,"B");
                            if(last) {
                                if(cargo.isEmpty()) { commandResults.add(0); includeCargo=true; break; }
                                side=cargo.size()%2==0; child=cargo.remove(cargo.size()-1);
                            } else cargo.remove(child);
                            Method unload=customType.getDeclaredMethod("a",ref.unitBase,boolean.class,boolean.class);
                            unload.setAccessible(true); result=(Boolean)unload.invoke(parent,child,force,side);
                        }
                        commandResults.add(result?1:0);
                        includeCargo=true;
                        includeTransport=includeTransforms=includeTargetTimers=true;
                        includeUnload=true;
                    }
                    case "clearCargo" -> {
                        Object u=world.reference(in.nextInt()); boolean kill=in.nextInt()!=0;
                        if (ref.apk) {
                            // APK 把 h(bool) 内联到 di()；只替换输入条件，执行真实清舱方法后恢复。
                            Object definition=ReferenceUnits.get(u,"x"), saved=ReferenceUnits.get(definition,"eV");
                            Class<?> logic=Class.forName(ref.prefix+"game.units.custom.logicBooleans.LogicBoolean");
                            ReferenceUnits.set(definition,"eV",ReferenceUnits.field(logic,kill ? "trueBoolean":"falseBoolean").get(null));
                            try {
                                Method clear=customType.getDeclaredMethod("di");
                                clear.setAccessible(true); clear.invoke(u);
                            } finally { ReferenceUnits.set(definition,"eV",saved); }
                        } else customType.getMethod("h",boolean.class).invoke(u,kill);
                    }
                    case "transport" -> {
                        Object u=world.reference(in.nextInt());
                        world.set(u,"cN",world.reference(in.nextInt()));
                        includeTransport=true;
                    }
                    case "targetTimer" -> {
                        Object u=world.reference(in.nextInt());
                        world.set(u,ref.apk ? "U":"S",Float.intBitsToFloat(ReferenceUnits.read(in,1)[0]));
                        includeTargetTimers=true;
                    }
                    case "attackTimer" -> {
                        Object u=world.reference(in.nextInt());
                        world.set(u,ref.apk ? "V":"T",Float.intBitsToFloat(ReferenceUnits.read(in,1)[0]));
                        includeTargetTimers=true;
                    }
                    case "targetEligible" -> {
                        Object u=world.reference(in.nextInt());
                        boolean enabled=in.nextInt()!=0;
                        ReferenceUnits.set(u,"targetCapable",enabled);
                        ReferenceUnits.set(u,"targetRange",1000f);
                        if (!ref.apk) ReferenceUnits.set(u,"skipOrders",false);
                        // 本组只对照计时推进，不进入空间搜索或炮塔目标处理。
                        ReferenceUnits.set(u,"canSearch",false);
                        ReferenceUnits.set(u,"activeTurrets",0);
                    }
                    case "targetProfile" -> {
                        Object u=world.reference(in.nextInt());
                        int[] profile=ReferenceUnits.read(in,6);
                        targetClasses.put(u,profile[1]);
                        int flags=profile[3];
                        float range=Float.intBitsToFloat(profile[4]);
                        Field mode=ReferenceUnits.field(ref.orderable,ref.apk ? "R":"P");
                        String name=switch (profile[5]) {
                            case 0 -> "b";
                            case 1 -> "a";
                            case 2 -> "c";
                            case 3 -> "d";
                            case 4 -> "e";
                            case 5 -> "f";
                            default -> throw new IllegalArgumentException("Invalid attack mode");
                        };
                        mode.set(u,ReferenceUnits.field(mode.getType(),name).get(null));
                        ReferenceUnits.set(u,"targetable",(flags&8)==0);
                        if ((flags&16)!=0) {
                            // 本组只有一个带敌对掩码的观察者，按其同盟关系装载真实队伍对象。
                            String alliance=ref.apk ? "s":"r";
                            int own=(int)ReferenceUnits.get(world.get(u,"bX"),ref.apk ? "l":"k");
                            for (var team:world.teams.entrySet()) {
                                int id=team.getKey();
                                if (id==-1) continue;
                                ReferenceUnits.set(team.getValue(),alliance,(profile[2]&(1<<id))!=0 ? id:own);
                            }
                        }
                        ReferenceUnits.set(u,"targetCapable",(flags&1)!=0);
                        ReferenceUnits.set(u,"canSearch",(flags&2)!=0);
                        ReferenceUnits.set(u,"targetRange",range);
                        if (ReferenceUnits.get(u,ref.apk ? "cN":"cL")==null) ReferenceUnits.set(u,"activeTurrets",0);
                        if (!ref.apk) ReferenceUnits.set(u,"skipOrders",false);
                        includeTargets=includeTargetTimers=true;
                    }
                    case "pose" -> pose(in);
                    case "updateAttachments" -> {
                        Object parent=world.reference(in.nextInt()); time(in.nextInt());
                        float delta=Float.intBitsToFloat(ReferenceUnits.read(in,1)[0]);
                        Class<?> component=Class.forName(ref.prefix+"game.units.custom.b.m");
                        component.getMethod("b",customType,float.class).invoke(ReferenceUnits.field(component,"a").get(null),parent,delta);
                    }
                    case "events" -> events(in);
                    case "emit" -> emit(in);
                    case "process" -> processEvents();
                    case "attach" -> {
                        Object parent=world.reference(in.nextInt()),child=world.reference(in.nextInt());
                        short slot=in.nextShort(); time(in.nextInt());
                        Object definition=customType.getMethod("a",short.class).invoke(parent,slot);
                        if (!(Boolean)customType.getMethod("a",ref.orderable,attachmentSlotType).invoke(parent,child,definition))
                            throw new IllegalStateException("Attach rejected");
                    }
                    case "detach" -> {
                        Object child=world.reference(in.nextInt()); time(in.nextInt());
                        ref.orderable.getMethod(ref.apk ? "bg":"bx").invoke(child);
                    }
                    case "targets" -> targets(in);
                    case "turretRuntime" -> turretRuntime(in);
                    case "weapons" -> weapons(in);
                    case "ammo" -> {
                        Object unit=world.reference(in.nextInt());
                        int count=in.nextInt();
                        if (count!=(int)ReferenceUnits.get(unit,"activeTurrets")) throw new IllegalArgumentException("Ammo count");
                        ammoDefinitions.put(unit,ReferenceUnits.read(in,count*13));
                    }
                    case "area" -> {
                        Object unit=world.reference(in.nextInt());
                        int count=in.nextInt();
                        if (count!=(int)ReferenceUnits.get(unit,"activeTurrets")) throw new IllegalArgumentException("Area count");
                        areaDefinitions.put(unit,ReferenceUnits.read(in,count*5));
                    }
                    case "randomSeed" -> {
                        ReferenceUnits.set(ref.engine,ref.apk ? "bG":"bJ",ReferenceUnits.read(in,1)[0]);
                        includeWeapons=true;
                    }
                    case "combatStats" -> {
                        Object unit=world.reference(in.nextInt());
                        int[] stats=ReferenceUnits.read(in,combatFields.length);
                        ReferenceUnits.set(unit,combatFields[0],stats[0]);
                        ReferenceUnits.set(unit,combatFields[1],Float.intBitsToFloat(stats[1]));
                        ReferenceUnits.set(unit,combatFields[2],stats[2]);
                        ReferenceUnits.set(unit,combatFields[3],Float.intBitsToFloat(stats[3]));
                        includeWeapons=true;
                    }
                    case "layers" -> layers(in);
                    case "tiles" -> tiles(in);
                    case "fall" -> fall(in);
                    case "step" -> step(Float.intBitsToFloat(ReferenceUnits.read(in,1)[0]));
                    case "footprint" -> footprint(in);
                    case "buildings" -> buildings(in);
                    case "move" -> {
                        Object u=world.reference(in.nextInt()); int[] target=ReferenceUnits.read(in,2);
                        ref.orderable.getMethod(ref.apk ? "b":"d",float.class,float.class)
                            .invoke(u,Float.intBitsToFloat(target[0]),Float.intBitsToFloat(target[1]));
                    }
                    case "form" -> world.form(in,new PrintWriter(Writer.nullWriter()));
                    case "kill", "check", "erase", "remove" -> {
                        Object u=world.reference(in.nextInt()); time(in.nextInt());
                        String method=switch(op) { case "kill" -> ref.apk ? "be":"bv";
                            case "check" -> ref.apk ? "bM":"ch"; default -> "a"; };
                        ref.unitBase.getMethod(method).invoke(u);
                        if (op.equals("remove") && !(Boolean)baseValue(u,ref.apk ? "bX":"bV")) {
                            world.index.getClass().getMethod("a").invoke(world.index);
                            Object nearby=world.index.getClass().getMethod("b",float.class,float.class,float.class)
                                .invoke(world.index,baseValue(u,ref.motionFields[0]),baseValue(u,ref.motionFields[1]),1f);
                            boolean found=false;
                            for (Object candidate:(Iterable<?>)nearby) if (candidate==u) found=true;
                            if (!found) throw new AssertionError("Direct removal must retain its spatial reference after refresh");
                        }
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
        new ReferenceLifecycle(args[3].equals("apk"),Path.of(args[2]),args.length>4 ? args[4]:"")
            .run(Path.of(args[0]),Path.of(args[1]));
    }
}
