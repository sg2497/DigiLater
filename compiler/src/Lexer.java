// Lexer.java -- lesson 1. YOUR CODE GOES HERE.
//
// Walk through src one character at a time with an index i.
// At each position, look at src.charAt(i) and decide what starts here:
//
//   whitespace (' ', '\t', '\r', '\n')  -> skip it. On '\n', line++.
//   "--"                                 -> comment: skip to the end of the line.
//   a letter                             -> NAME: keep taking letters, digits and '_'.
//                                           Store it lowercased (VHDL ignores case).
//   '  then 0 or 1  then '               -> CHAR, text "0" or "1".
//   "<="                                 -> ASSIGN  (look at the next char too!)
//   ; : ( ) ,                            -> SEMI COLON LPAREN RPAREN COMMA
//   anything else                        -> ERROR token with that one character,
//                                           then keep going.
// At the very end, add one END token.
//
// Handy Java:
//   src.length()                    number of characters
//   src.charAt(i)                   character at i (a char)
//   Character.isLetter(c), Character.isDigit(c), Character.isWhitespace(c)
//   Character.toLowerCase(c)        lowercase one char
//   StringBuilder sb = new StringBuilder();  sb.append(c);  sb.toString()
//   String.valueOf(c)               one char as a String
//   out.add(new Token(Token.Kind.NAME, text, line));   add a token
//   Before reading src.charAt(i + 1), check i + 1 < src.length().
import java.util.ArrayList;
import java.util.List;

public class Lexer {

    public static List<Token> lex(String src) {
        List<Token> out = new ArrayList<>();
        int i = 0;
        int line = 1;

        StringBuilder sb = new StringBuilder();
        while (i < src.length()) {
            char c = src.charAt(i);

            if (c == ' ' || c == '\t' || c == '\r' || c == '\n') {
                flush(sb, out, line);
                if (c == '\n') {
                    line++;
                }
            } else if (c == '<') {
                flush(sb, out, line);
                i++;
                c = src.charAt(i);
                if (c == '='){
                    out.add(new Token(Token.Kind.ASSIGN, "", line));
                }else{
                    out.add(new Token(Token.Kind.ERROR, "<", line));
                }
            } else if (c == '-') {
                i++;
                c = src.charAt(i);
                if (c == '-'){
                    while(i < src.length() && src.charAt(i)!= '\n'){
                        i++;
                    }
                }
                line++;                    // TODO step 5: comments
            } else if (c == ':') {
                flush(sb, out, line);
                out.add(new Token(Token.Kind.COLON, "", line));
            } else if (c == ';') {
                flush(sb, out, line);
                out.add(new Token(Token.Kind.SEMI, "", line));
            }else if (c == '(') {
                flush(sb, out, line);
                out.add(new Token(Token.Kind.LPAREN, "", line));
            }else if (c == ')') {
                flush(sb, out, line);
                out.add(new Token(Token.Kind.RPAREN, "", line));
            } else if (c == ',') {
                flush(sb, out, line);
                out.add(new Token(Token.Kind.COMMA, "", line));
            } else if (c == '\'') {
                flush(sb, out, line);
                i++;                       // move to the 0 or 1
                c = src.charAt(i);
                if (c == '0') {
                    out.add(new Token(Token.Kind.CHAR, "0", line));
                } else {
                    out.add(new Token(Token.Kind.CHAR, "1", line));
                }
                i++;                       // move to the closing '
            } else {
                if (c >= 'A' && c <= 'Z'|| c >= 'a' && c <= 'z' || c >= '0' && c <= '9' || c == '_') {
                    if (c >= 'A' && c <= 'Z'){
                        c += 32;
                    }
                    sb.append(c);
                } else {
                    out.add(new Token(Token.Kind.ERROR,String.valueOf(c), line));
                }
                
            }
            i++;
        }
        flush(sb, out, line);
        out.add(new Token(Token.Kind.END, "", line));
        return out;
    }

    private static void flush(StringBuilder sb, List<Token> out, int line) {
        if (sb.length() > 0) {
            out.add(new Token(Token.Kind.NAME, sb.toString(), line));
            sb.setLength(0);
        }
    }
}
