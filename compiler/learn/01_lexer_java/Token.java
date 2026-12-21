// Token.java -- lesson 1: the lexer's output.  (Given: don't change.)

/** One token: what kind it is, the characters it came from, and its line. */
public class Token {
    /** Every kind of token our VHDL subset has. */
    public enum Kind {
        NAME,    // identifier or keyword, stored lowercase: entity, a, xor, std_logic
        CHAR,    // character literal '0' or '1'       text = "0" or "1"
        ASSIGN,  // <=
        SEMI,    // ;
        COLON,   // :
        LPAREN,  // (
        RPAREN,  // )
        COMMA,   // ,
        END,     // end of input (always the last token)
        ERROR    // a character the lexer doesn't know; text = that character
    }

    public final Kind kind;
    public final String text;  // the characters it came from (lowercased for NAME)
    public final int line;     // line number, starting at 1 (for error messages)

    public Token(Kind kind, String text, int line) {
        this.kind = kind;
        this.text = text;
        this.line = line;
    }

    /** NAME(sum)  ASSIGN  CHAR(1)  ERROR(#) */
    @Override
    public String toString() {
        if (kind == Kind.NAME || kind == Kind.CHAR || kind == Kind.ERROR)
            return kind + "(" + text + ")";
        return kind.toString();
    }
}
