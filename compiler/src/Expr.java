// Expr.java -- lesson 2: an expression tree.  (Given: don't change.)
//
//   cout <= (a and b) or (cin and x);
//
// becomes this tree:
//
//              or
//            /    \
//         and      and
//        /   \    /   \
//       a     b  cin   x
//
// Every node is one of four kinds:
//   VAR    a signal name           name = "a"
//   CONST  '0' or '1'              name = "0" or "1"
//   NOT    not <child>             left = the child
//   BINARY <left> op <right>       op = "and", "or", "xor", "nand", "nor" or "xnor"

public class Expr {
    public enum Kind { VAR, CONST, NOT, BINARY }

    public final Kind kind;
    public final String name;   // VAR: the signal; CONST: "0" or "1"
    public final String op;     // BINARY only
    public final Expr left;     // NOT: the child; BINARY: left side
    public final Expr right;    // BINARY only

    private Expr(Kind kind, String name, String op, Expr left, Expr right) {
        this.kind = kind;
        this.name = name;
        this.op = op;
        this.left = left;
        this.right = right;
    }

    // Use these to build nodes:
    public static Expr var(String name)                    { return new Expr(Kind.VAR, name, null, null, null); }
    public static Expr constant(String bit)                { return new Expr(Kind.CONST, bit, null, null, null); }
    public static Expr not(Expr child)                     { return new Expr(Kind.NOT, null, null, child, null); }
    public static Expr binary(String op, Expr l, Expr r)   { return new Expr(Kind.BINARY, null, op, l, r); }

    /** The tree as text, operator first:  (or (and a b) (and cin x)) */
    @Override
    public String toString() {
        switch (kind) {
            case VAR:    return name;
            case CONST:  return "'" + name + "'";
            case NOT:    return "(not " + left + ")";
            default:     return "(" + op + " " + left + " " + right + ")";
        }
    }
}
