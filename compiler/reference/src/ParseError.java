// ParseError.java -- lesson 2.  (Given: don't change.)

/** Thrown by the parser when the input isn't valid VHDL (for our subset). */
public class ParseError extends RuntimeException {
    public final int line;

    public ParseError(String message, int line) {
        super("line " + line + ": " + message);
        this.line = line;
    }
}
