// Design.java -- lesson 2: everything the parser learns from one .vhd file.  (Given: don't change.)
import java.util.ArrayList;
import java.util.List;

public class Design {

    /** One port of the entity:  a : in std_logic */
    public static class Port {
        public final String name;
        public final String dir;   // "in" or "out"
        public Port(String name, String dir) { this.name = name; this.dir = dir; }
        @Override public String toString() { return dir + " " + name; }
    }

    /** One concurrent assignment:  x <= a xor b; */
    public static class Assign {
        public final String target;
        public final Expr value;
        public Assign(String target, Expr value) { this.target = target; this.value = value; }
        @Override public String toString() { return target + " <= " + value; }
    }

    public String name;                                // entity name
    public final List<Port> ports = new ArrayList<>();
    public final List<String> signals = new ArrayList<>();
    public final List<Assign> assigns = new ArrayList<>();

    /** A readable summary, one item per line (the tests compare against this). */
    @Override
    public String toString() {
        StringBuilder s = new StringBuilder("entity " + name + "\n");
        for (Port p : ports)     s.append("  port ").append(p).append("\n");
        for (String n : signals) s.append("  signal ").append(n).append("\n");
        for (Assign a : assigns) s.append("  ").append(a).append("\n");
        return s.toString();
    }
}
