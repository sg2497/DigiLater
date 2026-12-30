// Parser.java -- lesson 2: the parser (finished, with comments on every step).
//
// The parser reads the token list from the lexer, left to right, and
// builds a Design. Each grammar rule below becomes one method.
//
// The grammar (our VHDL subset). { x } means "x, zero or more times",
// [ x ] means "x, optional", and quoted words are NAME tokens with that text:
//
//   design     = entity architecture END
//   entity     = "entity" NAME "is"
//                "port" "(" portGroup { ";" portGroup } ")" ";"
//                "end" [ NAME ] ";"
//   portGroup  = NAME { "," NAME } ":" ( "in" | "out" ) "std_logic"
//   architecture = "architecture" NAME "of" NAME "is"
//                { "signal" NAME { "," NAME } ":" "std_logic" ";" }
//                "begin"
//                { NAME "<=" expr ";" }
//                "end" [ NAME ] ";"
//   expr       = factor { OP factor }       OP = and or xor nand nor xnor
//                                            (VHDL rule: all OPs in one chain must be the same word;
//                                             a and b or c  is an ERROR, it needs parentheses)
//   factor     = "not" factor
//              | "(" expr ")"
//              | CHAR
//              | NAME                       (but not an OP word or "not")
//
// The helpers below are given. Use them; they make every rule short.
import java.util.ArrayList;
import java.util.List;
import java.util.Set;

public class Parser {
    private final List<Token> toks;
    private int pos = 0;                 // index of the next unread token

    /** The operator words that can join factors in an expr. */
    public static final Set<String> OPS = Set.of("and", "or", "xor", "nand", "nor", "xnor");

    public Parser(List<Token> toks) {
        this.toks = toks;
    }

    // ------------------------------------------------------------------
    // Helpers (given)
    // ------------------------------------------------------------------

    /** The next token, without consuming it. */
    private Token peek() {
        return toks.get(pos);
    }

    /** Consume the next token and return it. Never moves past END. */
    private Token next() {
        Token t = toks.get(pos);
        if (t.kind != Token.Kind.END) pos++;
        return t;
    }

    /** True if the next token is this kind. */
    private boolean at(Token.Kind kind) {
        return peek().kind == kind;
    }

    /** True if the next token is the NAME word (e.g. atWord("signal")). */
    private boolean atWord(String word) {
        return peek().kind == Token.Kind.NAME && peek().text.equals(word);
    }

    /** Consume a token of this kind, or throw a ParseError. Returns it. */
    private Token expect(Token.Kind kind) {
        if (!at(kind)) throw error("expected " + kind + " but found " + peek());
        return next();
    }

    /** Consume the NAME word (e.g. expectWord("is")), or throw a ParseError. */
    private void expectWord(String word) {
        if (!atWord(word)) throw error("expected '" + word + "' but found " + peek());
        next();
    }

    /** Consume a NAME that is a plain identifier (not an OP word or "not"). Returns its text. */
    private String expectIdent() {
        Token t = expect(Token.Kind.NAME);
        if (OPS.contains(t.text) || t.text.equals("not"))
            throw new ParseError("expected a name but found the keyword '" + t.text + "'", t.line);
        return t.text;
    }

    /** Make an error that points at the next token's line. Use:  throw error("..."); */
    private ParseError error(String message) {
        return new ParseError(message, peek().line);
    }

    // ------------------------------------------------------------------
    // Entry points (given)
    // ------------------------------------------------------------------

    /** Parse a whole .vhd file. */
    public static Design parseDesign(String src) {
        Parser p = new Parser(Lexer.lex(src));
        Design d = new Design();
        p.parseEntity(d);
        p.parseArchitecture(d);
        p.expect(Token.Kind.END);
        return d;
    }

    /** Parse just one expression, like "(a and b) or c". Used by the tests. */
    public static Expr parseExpression(String src) {
        Parser p = new Parser(Lexer.lex(src));
        Expr e = p.parseExpr();
        p.expect(Token.Kind.END);       // nothing may be left over
        return e;
    }

    // ------------------------------------------------------------------
    // The rules. One method per grammar rule.
    // Each one reads exactly the tokens its rule describes, moving pos forward.
    // ------------------------------------------------------------------

    /**
     * expr = factor { OP factor }
     *
     * "a xor b xor c" goes like this:
     *   left = a
     *   sees xor -> right = b -> left = (xor a b)
     *   sees xor -> right = c -> left = (xor (xor a b) c)
     *   sees END -> not an OP, stop, return left
     */
    Expr parseExpr() {
        Expr left = parseFactor();               // the first factor
        String firstOp = null;                   // the first OP in this chain (none yet)

        // { OP factor }: keep going while the next token is an operator word
        while (peek().kind == Token.Kind.NAME && OPS.contains(peek().text)) {
            String op = next().text;             // take the OP ("and"), finger moves to the next factor

            // VHDL rule: one chain may only use one kind of OP. "a and b or c" needs parentheses.
            if (firstOp == null) {
                firstOp = op;
            } else if (!op.equals(firstOp)) {
                throw error("mixing '" + firstOp + "' and '" + op + "' needs parentheses");
            }

            Expr right = parseFactor();          // the factor after the OP
            left = Expr.binary(op, left, right); // what we had so far becomes the left child
        }
        return left;
    }

    /**
     * factor = "not" factor | "(" expr ")" | CHAR | NAME
     *
     * Look at the next token (peek) to decide which of the 4 shapes this is.
     */
    Expr parseFactor() {
        // not a        ->  (not a)
        if (atWord("not")) {
            next();                              // take "not"
            Expr child = parseFactor();          // only the NEXT factor: "not a and b" is (and (not a) b)
            return Expr.not(child);
        }

        // ( a and b )  ->  whatever is inside. The recursion: a whole expr can sit in here.
        if (at(Token.Kind.LPAREN)) {
            next();                              // take "("
            Expr inside = parseExpr();           // parse everything up to the matching ")"
            expect(Token.Kind.RPAREN);           // there must be a ")" now, or it's an error
            return inside;                       // the parentheses themselves leave no node: they only group
        }

        // '1'          ->  CONST 1
        if (at(Token.Kind.CHAR)) {
            Token t = next();
            return Expr.constant(t.text);
        }

        // a            ->  VAR a   (expectIdent throws if it's not a plain name, e.g. "and" or ";")
        return Expr.var(expectIdent());
    }

    /**
     * entity = "entity" NAME "is" "port" "(" portGroup { ";" portGroup } ")" ";" "end" [NAME] ";"
     * portGroup = NAME { "," NAME } ":" ( "in" | "out" ) "std_logic"
     */
    void parseEntity(Design d) {
        // entity full_adder is
        expectWord("entity");
        d.name = expectIdent();
        expectWord("is");

        // port (
        expectWord("port");
        expect(Token.Kind.LPAREN);

        // one port group per pass:   a, b, cin : in std_logic
        while (true) {
            List<String> names = readNameList();     // a, b, cin
            expect(Token.Kind.COLON);                // :

            String dir;                              // in / out
            if (atWord("in") || atWord("out")) {
                dir = next().text;
            } else {
                throw error("expected 'in' or 'out' but found " + peek());
            }
            expectWord("std_logic");

            for (String n : names) {
                d.ports.add(new Design.Port(n, dir));
            }

            if (at(Token.Kind.SEMI)) {               // ";" means another group follows
                next();
            } else {
                break;                               // no ";" means the port list is over
            }
        }

        // );
        expect(Token.Kind.RPAREN);
        expect(Token.Kind.SEMI);

        // end full_adder;
        parseEnd();
    }

    /**
     * architecture = "architecture" NAME "of" NAME "is"
     *                { "signal" NAME { "," NAME } ":" "std_logic" ";" }
     *                "begin" { NAME "<=" expr ";" } "end" [NAME] ";"
     */
    void parseArchitecture(Design d) {
        // architecture rtl of full_adder is
        expectWord("architecture");
        expectIdent();                               // the architecture's own name (rtl): we don't need it
        expectWord("of");
        int ofLine = peek().line;
        String of = expectIdent();                   // which entity this architecture belongs to
        if (!of.equals(d.name)) {
            throw new ParseError("architecture is for '" + of + "' but the entity is '" + d.name + "'", ofLine);
        }
        expectWord("is");

        // signal x : std_logic;      (zero or more of these lines)
        while (atWord("signal")) {
            next();                                  // take "signal"
            d.signals.addAll(readNameList());        // x   (or x, y, z)
            expect(Token.Kind.COLON);
            expectWord("std_logic");
            expect(Token.Kind.SEMI);
        }

        // begin
        expectWord("begin");

        // x <= a xor b;              (repeat until we reach "end")
        while (!atWord("end")) {
            String target = expectIdent();           // x
            expect(Token.Kind.ASSIGN);               // <=
            Expr value = parseExpr();                // a xor b   -> a tree
            expect(Token.Kind.SEMI);                 // ;
            d.assigns.add(new Design.Assign(target, value));
        }

        // end rtl;
        parseEnd();
    }

    // ------------------------------------------------------------------
    // Small pieces used by the rules above
    // ------------------------------------------------------------------

    /** NAME { "," NAME }   e.g. "a, b, cin" -> [a, b, cin] */
    private List<String> readNameList() {
        List<String> names = new ArrayList<>();
        names.add(expectIdent());
        while (at(Token.Kind.COMMA)) {
            next();                                  // take ","
            names.add(expectIdent());
        }
        return names;
    }

    /** "end" [ NAME ] ";"   e.g. "end full_adder;" or "end;" */
    private void parseEnd() {
        expectWord("end");
        if (at(Token.Kind.NAME)) next();             // the name after end is optional
        expect(Token.Kind.SEMI);
    }
}
