// TestNetlist.java -- stage 3, piece 1 tests. (Given: don't change.)
// Build:  javac -d out src/*.java test/*.java   (from the compiler folder)
// Run:    java -cp out TestNetlist
import java.nio.file.Files;
import java.nio.file.Path;
import java.util.HashMap;
import java.util.Map;

public class TestNetlist {
    static int failures = 0;

    static void pass(String name) { System.out.println("PASS  " + name); }
    static void fail(String name, String want, String got) {
        failures++;
        System.out.println("FAIL  " + name + "\n  want: " + want + "\n  got:  " + got);
    }

    /** A netlist with inputs a, b, c (n0, n1, n2); build one expression; compare the node list. */
    static void build(String name, String expr, String wantNodes, int wantWire) {
        String got;
        try {
            Netlist n = new Netlist();
            n.addInput("a"); n.addInput("b"); n.addInput("c");
            int w = n.build(Parser.parseExpression(expr));
            got = n.toString().replace("\n", " | ") + "result n" + w;
        } catch (RuntimeException e) { got = "crash: " + e; }
        String want = wantNodes + " | result n" + wantWire;
        want = want.replace(" |  | ", " | ");
        if (got.equals(want)) pass(name); else fail(name, want, got);
    }

    static final String ABC = "n0 = in a | n1 = in b | n2 = in c | ";

    public static void main(String[] args) throws Exception {
        System.out.println("-- piece 1: build(Expr)");
        build("a name adds nothing",  "b",              ABC, 1);
        build("constant",             "'1'",            ABC + "n3 = '1'", 3);
        build("not",                  "not a",          ABC + "n3 = not n0", 3);
        build("one gate",             "a and b",        ABC + "n3 = and n0 n1", 3);
        build("children first",       "(a and b) or c", ABC + "n3 = and n0 n1 | n4 = or n3 n2", 4);
        build("left, then right",     "(a xor b) nand (b nor c)",
                                      ABC + "n3 = xor n0 n1 | n4 = nor n1 n2 | n5 = nand n3 n4", 5);
        build("not of a group",       "not (a or c)",   ABC + "n3 = or n0 n2 | n4 = not n3", 4);
        build("chain",                "a xor b xor c",  ABC + "n3 = xor n0 n1 | n4 = xor n3 n2", 4);

        try {
            Netlist n = new Netlist(); n.addInput("a");
            n.build(Parser.parseExpression("a and zzz"));
            fail("unknown signal", "an IllegalArgumentException", "no error");
        } catch (IllegalArgumentException e) {
            pass("unknown signal   (" + e.getMessage() + ")");
        } catch (RuntimeException e) {
            fail("unknown signal", "an IllegalArgumentException", "crash: " + e);
        }

        System.out.println("-- the real file: does the netlist ADD like circ_full_adder.c?");
        Path p = Path.of("examples", "full_adder.vhd");
        if (!Files.exists(p)) { System.out.println("FAIL  could not open examples/full_adder.vhd (run from the compiler folder)"); System.exit(1); }
        try {
            Netlist n = Netlist.fromDesign(Parser.parseDesign(Files.readString(p)));
            int gates = n.nodes.size() - 3;
            if (gates == 5) pass("full_adder: 5 gates"); else fail("full_adder: 5 gates", "5", "" + gates + "\n" + n);
            boolean ok = true;
            StringBuilder table = new StringBuilder();
            for (int i = 0; i < 8; i++) {
                boolean a = (i & 4) != 0, b = (i & 2) != 0, cin = (i & 1) != 0;
                Map<String, Boolean> in = new HashMap<>();
                in.put("a", a); in.put("b", b); in.put("cin", cin);
                boolean[] v = n.eval(in);
                int total = (a ? 1 : 0) + (b ? 1 : 0) + (cin ? 1 : 0);
                boolean sum = v[n.outputs.get("sum")], cout = v[n.outputs.get("cout")];
                boolean right = sum == ((total & 1) == 1) && cout == (total >= 2);
                if (!right) ok = false;
                table.append(String.format("  a=%d b=%d cin=%d -> sum=%d cout=%d %s%n",
                    a ? 1 : 0, b ? 1 : 0, cin ? 1 : 0, sum ? 1 : 0, cout ? 1 : 0, right ? "" : "  <-- wrong"));
            }
            if (ok) pass("full_adder truth table"); else fail("full_adder truth table", "a + b + cin = cout,sum", "\n" + table);
        } catch (RuntimeException e) {
            fail("full_adder", "a netlist", "crash: " + e);
        }

        System.out.println("\n" + (failures > 0 ? "NOT YET" : "ALL PASS") + " (" + failures + " failed)");
        System.exit(failures > 0 ? 1 : 0);
    }
}
