// Parser.java -- lesson 2. YOUR CODE GOES HERE (the three TODO methods).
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
    // YOUR PART. Do them in this order: the tests are ordered the same way.
    // ------------------------------------------------------------------

    /**
     * Part 1.  expr = factor { OP factor }
     * Parse the first factor. Then, while the next token is an OP word,
     * consume it, parse another factor, and combine:  left = Expr.binary(op, left, right).
     * Remember the first OP you saw; if a later one is different, throw error(...).
     */
    Expr parseExpr() {
        // TODO
        throw error("parseExpr not written yet");
    }

    /**
     * Part 1.  factor = "not" factor | "(" expr ")" | CHAR | NAME
     * Look at peek() to decide which one. Note: two of these call back into
     * parseExpr / parseFactor. That's the recursion that builds the tree.
     */
    Expr parseFactor() {
        // TODO
        throw error("parseFactor not written yet");
    }

    /**
     * Part 2.  entity = "entity" NAME "is" "port" "(" portGroup { ";" portGroup } ")" ";" "end" [NAME] ";"
     * Set d.name, and add one Design.Port per name to d.ports.
     */
    void parseEntity(Design d) {
        // TODO
        throw error("parseEntity not written yet");
    }

    /**
     * Part 3.  architecture = "architecture" NAME "of" NAME "is" {signal decl} "begin" {assignment} "end" [NAME] ";"
     * Add signal names to d.signals and each assignment to d.assigns.
     * (Check that the NAME after "of" is d.name; if not, throw error(...).)
     */
    void parseArchitecture(Design d) {
        // TODO
        throw error("parseArchitecture not written yet");
    }
}
