import java.io.*;
import java.lang.reflect.*;
import java.nio.file.Path;
import java.util.*;

/** 将输入格装入原版的地图和层对象，仅导出原版生成的代价。 */
public final class ReferenceMap {
    final ReferenceUnits ref;
    final Class<?> tileClass, layerClass, costClass, pathClass, kindClass;
    final Map<Integer,Integer> indices = new HashMap<>();
    final List<Object> palette = new ArrayList<>();
    final boolean apk;
    Object path;

    ReferenceMap(boolean apk, Path jar) throws Exception {
        this(new ReferenceUnits(apk,jar),jar);
    }

    ReferenceMap(ReferenceUnits ref, Path jar) throws Exception {
        this.ref = ref;
        this.apk = ref.apk;
        tileClass = Class.forName(ref.prefix + "game.b." + (apk ? "i" : "g"));
        layerClass = Class.forName(ref.prefix + "game.b." + (apk ? "g" : "e"));
        pathClass = ReferenceUnits.field(ref.engineBase, apk ? "bR" : "bU").getType();
        costClass = ReferenceUnits.field(pathClass, "v").getType().getComponentType();
        kindClass = ReferenceUnits.field(costClass, "a").getType();
        ReferenceMath.verifySource(costClass, jar);
        ReferenceMath.verifySource(tileClass, jar);
    }

    short tile(int flags, int cost) throws Exception {
        if ((flags & 1) == 0) return 0;
        int key = flags | cost << 8;
        Integer existing = indices.get(key);
        if (existing != null) return existing.shortValue();
        Object t = ReferenceUnits.UNSAFE.allocateInstance(tileClass);
        String[] names = {"e","f","g","h","k","i"};
        for (int i=0; i<names.length; i++) ReferenceUnits.set(t,names[i], (flags & (2<<i)) != 0);
        ReferenceUnits.set(t,"j",(byte)cost);
        int index = palette.size();
        palette.add(t);
        indices.put(key,index);
        return (short)index;
    }

    void run(DataInputStream in, DataOutputStream out, boolean groups) throws Exception {
        int width = in.readInt(), height = in.readInt(), count = width * height;
        Object map = ReferenceUnits.get(ref.engine, apk ? "bI" : "bL");
        ReferenceUnits.set(map, apk ? "D" : "C", width);
        ReferenceUnits.set(map, apk ? "E" : "D", height);
        indices.clear(); palette.clear(); palette.add(null);
        short[][] layers = new short[3][count];
        for (int i=0; i<count; i++) for (short[] layer : layers)
            layer[i] = tile(in.readUnsignedByte(),in.readByte());
        Object objects = Array.newInstance(tileClass,palette.size());
        for (int i=1;i<palette.size();i++) Array.set(objects,i,palette.get(i));
        ReferenceUnits.set(map,apk ? "C" : "B",objects);
        String[] names = {"u","y","x"};
        for (int k=0;k<3;k++) {
            Object layer = ReferenceUnits.UNSAFE.allocateInstance(layerClass);
            ReferenceUnits.set(layer,"i",map);
            ReferenceUnits.set(layer,"n",width); ReferenceUnits.set(layer,"o",height);
            ReferenceUnits.set(layer,"q",layers[k]);
            ReferenceUnits.set(map,names[k],layer);
        }
        path = ReferenceUnits.UNSAFE.allocateInstance(pathClass);
        ReferenceUnits.set(path,"q",map);
        ReferenceUnits.set(path,"s",(short)width); ReferenceUnits.set(path,"t",(short)height);
        ReferenceUnits.set(path,"u",new ArrayList<>());
        Constructor<?> init = costClass.getDeclaredConstructor(pathClass,kindClass,int.class,int.class);
        init.setAccessible(true);
        for (Object kind : kindClass.getEnumConstants()) {
            Object cost = init.newInstance(path,kind,width,height);
            int type = ((Enum<?>)kind).ordinal();
            if (groups) {
                if (type == 1 || type >= 4) {
                    Method build = costClass.getDeclaredMethod(apk ? "a" : "b");
                    build.setAccessible(true);
                    build.invoke(cost);
                    for (short id : (short[])ReferenceUnits.get(cost,"g")) out.writeShort(id);
                }
                continue;
            }
            if (type == 1 || type >= 4) {
                Method clearance = costClass.getDeclaredMethod("a",ref.orderable);
                clearance.setAccessible(true);
                clearance.invoke(cost, new Object[]{null});
            }
            byte[][] data = new byte[4][];
            int k = 0;
            for (String f : new String[]{"d","e","f","j"}) data[k++] = (byte[])ReferenceUnits.get(cost,f);
            for (int i=0;i<count;i++) for (byte[] field : data) out.writeByte(field==null ? -1 : field[i]);
        }
    }

    public static void main(String[] args) throws Exception {
        var oracle = new ReferenceMap(args[3].equals("apk"),Path.of(args[2]));
        try (var in = new DataInputStream(new BufferedInputStream(new FileInputStream(args[0])));
             var out = new DataOutputStream(new BufferedOutputStream(new FileOutputStream(args[1])))) {
            int maps=in.readInt();
            boolean groups = args.length == 5 && args[4].equals("groups");
            for (int i=0;i<maps;i++) oracle.run(in,out,groups);
            if (in.read() != -1) throw new IOException("Unexpected map data");
        }
    }
}
