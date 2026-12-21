// TestLexer.java -- lesson 1 tests. (Given: don't change.)
// Build:  javac -d out src/*.java test/*.java   (from the compiler folder)
// Run:    java -cp out TestLexer
import java.nio.file.Files;
import java.nio.file.Path;
import java.util.List;
import java.util.StringJoiner;

public class TestLexer {
    static int failures = 0;

    static String showAll(List<Token> ts) {
        StringJoiner s = new StringJoiner(" ");
        for (Token t : ts) s.add(t.toString());
        return s.toString();
    }

    static void check(String name, String src, String want) {
        String got = showAll(Lexer.lex(src));
        if (got.equals(want)) {
            System.out.println("PASS  " + name);
        } else {
            failures++;
            System.out.println("FAIL  " + name + "\n  want: " + want + "\n  got:  " + got);
        }
    }

    static void checkLine(String name, String src, int index, int wantLine) {
        List<Token> ts = Lexer.lex(src);
        int got = index < ts.size() ? ts.get(index).line : -1;
        if (got == wantLine) System.out.println("PASS  " + name);
        else { failures++; System.out.println("FAIL  " + name + "\n  want line " + wantLine + ", got " + got); }
    }

    public static void main(String[] args) throws Exception {
        // 1. small pieces, one idea each
        check("empty input",     "",             "END");
        check("one name",        "sum",          "NAME(sum) END");
        check("spaces/newlines", "  a \n\t b ",  "NAME(a) NAME(b) END");
        check("lowercase",       "Cout XOR B",   "NAME(cout) NAME(xor) NAME(b) END");
        check("digits, _",       "q_1 en2",      "NAME(q_1) NAME(en2) END");
        check("assign",          "y<=a;",        "NAME(y) ASSIGN NAME(a) SEMI END");
        check("punctuation",     "( a , b ) :",  "LPAREN NAME(a) COMMA NAME(b) RPAREN COLON END");
        check("char literals",   "x <= '1'; y <= '0';",
              "NAME(x) ASSIGN CHAR(1) SEMI NAME(y) ASSIGN CHAR(0) SEMI END");
        check("comment",         "a -- ignore me ; <=\nb", "NAME(a) NAME(b) END");
        check("comment at end",  "a -- no newline after", "NAME(a) END");
        check("unknown char",    "a # b",        "NAME(a) ERROR(#) NAME(b) END");
        check("lone <",          "a < b",        "NAME(a) ERROR(<) NAME(b) END");
        checkLine("line numbers", "a\n\n-- c\nb", 1, 4);   // token 1 (b) is on line 4

        // 2. the real file
        Path p = Path.of("examples", "full_adder.vhd");
        if (!Files.exists(p)) { System.out.println("FAIL  could not open examples/full_adder.vhd (run from the compiler folder)"); System.exit(1); }
        check("full_adder.vhd", Files.readString(p),
            "NAME(entity) NAME(full_adder) NAME(is) "
            + "NAME(port) LPAREN NAME(a) COMMA NAME(b) COMMA NAME(cin) COLON NAME(in) NAME(std_logic) SEMI "
            + "NAME(sum) COMMA NAME(cout) COLON NAME(out) NAME(std_logic) RPAREN SEMI "
            + "NAME(end) NAME(full_adder) SEMI "
            + "NAME(architecture) NAME(rtl) NAME(of) NAME(full_adder) NAME(is) "
            + "NAME(signal) NAME(x) COLON NAME(std_logic) SEMI "
            + "NAME(begin) "
            + "NAME(x) ASSIGN NAME(a) NAME(xor) NAME(b) SEMI "
            + "NAME(sum) ASSIGN NAME(x) NAME(xor) NAME(cin) SEMI "
            + "NAME(cout) ASSIGN LPAREN NAME(a) NAME(and) NAME(b) RPAREN NAME(or) "
            + "LPAREN NAME(cin) NAME(and) NAME(x) RPAREN SEMI "
            + "NAME(end) NAME(rtl) SEMI END");

        System.out.println("\n" + (failures > 0 ? "NOT YET" : "ALL PASS") + " (" + failures + " failed)");
        System.exit(failures > 0 ? 1 : 0);
    }
}
