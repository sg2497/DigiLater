// TestParser.java -- lesson 2 tests. (Given: don't change.)
// Build:  javac -d out src/*.java test/*.java   (from the compiler folder)
// Run:    java -cp out TestParser
import java.nio.file.Files;
import java.nio.file.Path;

public class TestParser {
    static int failures = 0;

    static void pass(String name) { System.out.println("PASS  " + name); }
    static void fail(String name, String want, String got) {
        failures++;
        System.out.println("FAIL  " + name + "\n  want: " + want + "\n  got:  " + got);
    }

    /** Parse an expression and compare its tree (as text). */
    static void expr(String name, String src, String want) {
        String got;
        try { got = Parser.parseExpression(src).toString(); }
        catch (ParseError e) { got = "ParseError: " + e.getMessage(); }
        catch (RuntimeException e) { got = "crash: " + e; }
        if (got.equals(want)) pass(name); else fail(name, want, got);
    }

    /** This expression must be rejected with a ParseError. */
    static void exprError(String name, String src) {
        try {
            Expr e = Parser.parseExpression(src);
            fail(name, "a ParseError", "no error, got tree " + e);
        } catch (ParseError e) {
            if (e.getMessage().contains("not written yet")) fail(name, "a ParseError", e.getMessage());
            else pass(name + "   (" + e.getMessage() + ")");
        } catch (RuntimeException e) {
            fail(name, "a ParseError", "crash: " + e);
        }
    }

    /** Parse a whole design and compare its summary. */
    static void design(String name, String src, String want) {
        String got;
        try { got = Parser.parseDesign(src).toString(); }
        catch (ParseError e) { got = "ParseError: " + e.getMessage(); }
        catch (RuntimeException e) { got = "crash: " + e; }
        if (got.equals(want)) pass(name);
        else fail(name, want.replace("\n", " | "), got.replace("\n", " | "));
    }

    static void designError(String name, String src, int wantLine) {
        try {
            Parser.parseDesign(src);
            fail(name, "a ParseError on line " + wantLine, "no error");
        } catch (ParseError e) {
            if (e.line == wantLine) pass(name + "   (" + e.getMessage() + ")");
            else fail(name, "a ParseError on line " + wantLine, e.getMessage());
        } catch (RuntimeException e) {
            fail(name, "a ParseError on line " + wantLine, "crash: " + e);
        }
    }

    public static void main(String[] args) throws Exception {
        System.out.println("-- part 1: expressions (parseExpr, parseFactor)");
        expr("one name",            "a",                       "a");
        expr("constant",            "'1'",                     "'1'");
        expr("not",                 "not a",                   "(not a)");
        expr("one op",              "a and b",                 "(and a b)");
        expr("chain, left first",   "a xor b xor c",           "(xor (xor a b) c)");
        expr("parentheses",         "(a)",                     "a");
        expr("parens group",        "a and (b or c)",          "(and a (or b c))");
        expr("full adder carry",    "(a and b) or (cin and x)","(or (and a b) (and cin x))");
        expr("not binds tight",     "not a and b",             "(and (not a) b)");
        expr("not of group",        "not (a xor b)",           "(not (xor a b))");
        expr("not not",             "not not a",               "(not (not a))");
        expr("all the ops",         "(a nand b) nor (c xnor '0')", "(nor (nand a b) (xnor c '0'))");
        exprError("mixed ops need parens", "a and b or c");
        exprError("missing right side",    "a and");
        exprError("unclosed paren",        "(a or b");
        exprError("op where a name goes",  "and b");
        exprError("leftover token",        "a b");

        System.out.println("-- part 2: entity (parseEntity)");
        String arch = "architecture r of e is begin end r;";
        design("one port",
            "entity e is port ( a : in std_logic ); end e; " + arch,
            "entity e\n  port in a\n");
        design("port groups",
            "entity e is port ( a, b : in std_logic; y : out std_logic ); end e; " + arch,
            "entity e\n  port in a\n  port in b\n  port out y\n");
        design("end without name",
            "entity e is port ( a : in std_logic ); end; " + arch,
            "entity e\n  port in a\n");
        designError("bad direction",
            "entity e is\nport ( a : sideways std_logic );\nend e; " + arch, 2);

        System.out.println("-- part 3: architecture (parseArchitecture)");
        String ent = "entity e is port ( a, b : in std_logic; y : out std_logic ); end e;\n";
        design("one assignment",
            ent + "architecture r of e is begin y <= a and b; end r;",
            "entity e\n  port in a\n  port in b\n  port out y\n  y <= (and a b)\n");
        design("signals",
            ent + "architecture r of e is signal s, t : std_logic; signal u : std_logic; begin y <= s; end r;",
            "entity e\n  port in a\n  port in b\n  port out y\n  signal s\n  signal t\n  signal u\n  y <= s\n");
        designError("wrong entity after 'of'",
            ent + "architecture r of other is begin end r;", 2);
        designError("missing ;",
            ent + "architecture r of e is begin\ny <= a\nend r;", 4);   // noticed at 'end' on line 4

        System.out.println("-- the real file");
        Path p = Path.of("examples", "full_adder.vhd");
        if (!Files.exists(p)) { System.out.println("FAIL  could not open examples/full_adder.vhd (run from the compiler folder)"); System.exit(1); }
        design("full_adder.vhd", Files.readString(p),
            "entity full_adder\n"
            + "  port in a\n  port in b\n  port in cin\n  port out sum\n  port out cout\n"
            + "  signal x\n"
            + "  x <= (xor a b)\n"
            + "  sum <= (xor x cin)\n"
            + "  cout <= (or (and a b) (and cin x))\n");

        System.out.println("\n" + (failures > 0 ? "NOT YET" : "ALL PASS") + " (" + failures + " failed)");
        System.exit(failures > 0 ? 1 : 0);
    }
}
