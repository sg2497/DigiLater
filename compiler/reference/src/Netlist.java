// Netlist.java -- stage 3: from expression trees to gates.
//
// The parser gave us trees:      cout <= (or (and a b) (and cin x))
// The emulator runs gates. A netlist is the list of gates, each one
// numbered, and each input of a gate is just the number of another node:
//
//   n0 = in a
//   n1 = in b
//   n2 = in cin
//   n3 = xor n0 n1        <- x
//   n4 = xor n3 n2        <- sum
//   n5 = and n0 n1
//   n6 = and n2 n3
//   n7 = or n5 n6         <- cout
//
// A node number is a WIRE. "n3" means "the wire coming out of node 3".
// Later stages place every node in a lane of a layer; this list is what they place.
//
// Given: everything except build() (piece 1, yours).
import java.util.ArrayList;
import java.util.LinkedHashMap;
import java.util.List;
import java.util.Map;

public class Netlist {

    /** One node: an input pin, a constant, or a gate. */
    public static class Node {
        public final String op;    // "in", "0", "1", "not", "and", "or", "xor", "nand", "nor", "xnor"
        public final int a;        // input wire (node number), or -1 if unused
        public final int b;        // second input wire, or -1 if unused ("not" has only a)
        public final String name;  // for "in" nodes: the port name

        Node(String op, int a, int b, String name) {
            this.op = op; this.a = a; this.b = b; this.name = name;
        }
    }

    public final List<Node> nodes = new ArrayList<>();
    /** Signal name -> the wire (node number) that carries it. Inputs, internal signals and outputs. */
    public final Map<String, Integer> wires = new LinkedHashMap<>();
    /** Output port name -> its wire, in port order. */
    public final Map<String, Integer> outputs = new LinkedHashMap<>();

    // ------------------------------------------------------------------
    // Adding nodes (given). Each returns the new node's number.
    // ------------------------------------------------------------------

    /** An input pin. Also records it in wires, so build() can find it by name. */
    public int addInput(String name) {
        nodes.add(new Node("in", -1, -1, name));
        int id = nodes.size() - 1;
        wires.put(name, id);
        return id;
    }

    /** A constant '0' or '1'.  bit = "0" or "1". */
    public int addConst(String bit) {
        nodes.add(new Node(bit, -1, -1, null));
        return nodes.size() - 1;
    }

    /** A gate.  addGate("and", 0, 1) -> "and n0 n1".  For "not", pass b = -1. */
    public int addGate(String op, int a, int b) {
        nodes.add(new Node(op, a, b, null));
        return nodes.size() - 1;
    }

    // ------------------------------------------------------------------
    // PIECE 1 (yours): turn one expression tree into gates.
    // ------------------------------------------------------------------

    /**
     * Add the gates for this tree, and return the wire (node number) of its result.
     *
     * One case per Expr kind:
     *   VAR     look the name up in wires. Don't add anything: the wire already exists.
     *           If it isn't there, throw new IllegalArgumentException("unknown signal 'x'").
     *   CONST   addConst(...)
     *   NOT     build the child first, then addGate("not", childWire, -1)
     *   BINARY  build left, build right, then addGate(op, leftWire, rightWire)
     *
     * Children first, then the gate: a gate can only use wires that already exist.
     * Two of these cases call build() again. Same recursion as parseFactor, the other way round:
     * the parser BUILT the tree, this WALKS it.
     */
    public int build(Expr e) {
        // TODO
        throw new UnsupportedOperationException("build not written yet");
    }

    // ------------------------------------------------------------------
    // The whole design (given)
    // ------------------------------------------------------------------

    /**
     * Inputs first, then every assignment in file order.
     * (For now an assignment may only use signals assigned ABOVE it. full_adder is written that way.
     *  Piece 2 will lift that.)
     */
    public static Netlist fromDesign(Design d) {
        Netlist n = new Netlist();
        for (Design.Port p : d.ports)
            if (p.dir.equals("in")) n.addInput(p.name);
        for (Design.Assign a : d.assigns)
            n.wires.put(a.target, n.build(a.value));
        for (Design.Port p : d.ports) {
            if (!p.dir.equals("out")) continue;
            Integer w = n.wires.get(p.name);
            if (w == null) throw new IllegalArgumentException("output '" + p.name + "' is never assigned");
            n.outputs.put(p.name, w);
        }
        return n;
    }

    // ------------------------------------------------------------------
    // Simulate (given): this is how the tests check your gates do the right thing.
    // ------------------------------------------------------------------

    /** Value of every node, given the input pins' values (by name). Nodes only use earlier nodes, so one pass is enough. */
    public boolean[] eval(Map<String, Boolean> inputs) {
        boolean[] v = new boolean[nodes.size()];
        for (int i = 0; i < nodes.size(); i++) {
            Node n = nodes.get(i);
            boolean a = n.a >= 0 && v[n.a];
            boolean b = n.b >= 0 && v[n.b];
            switch (n.op) {
                case "in":   v[i] = inputs.getOrDefault(n.name, false); break;
                case "0":    v[i] = false; break;
                case "1":    v[i] = true; break;
                case "not":  v[i] = !a; break;
                case "and":  v[i] = a & b; break;
                case "or":   v[i] = a | b; break;
                case "xor":  v[i] = a ^ b; break;
                case "nand": v[i] = !(a & b); break;
                case "nor":  v[i] = !(a | b); break;
                case "xnor": v[i] = !(a ^ b); break;
                default: throw new IllegalStateException("unknown op " + n.op);
            }
        }
        return v;
    }

    /** n0 = in a / n3 = xor n0 n1 / ...  one node per line, then the outputs. */
    @Override
    public String toString() {
        StringBuilder s = new StringBuilder();
        for (int i = 0; i < nodes.size(); i++) {
            Node n = nodes.get(i);
            s.append("n").append(i).append(" = ");
            if (n.op.equals("in"))                       s.append("in ").append(n.name);
            else if (n.op.equals("0") || n.op.equals("1")) s.append("'").append(n.op).append("'");
            else if (n.b < 0)                            s.append(n.op).append(" n").append(n.a);
            else s.append(n.op).append(" n").append(n.a).append(" n").append(n.b);
            s.append("\n");
        }
        for (Map.Entry<String, Integer> o : outputs.entrySet())
            s.append("out ").append(o.getKey()).append(" = n").append(o.getValue()).append("\n");
        return s.toString();
    }
}
