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

        while (i < src.length()) {
            char c = src.charAt(i);

            // TODO: your cases here. Every path must move i forward,
            //       or the loop never ends.

            i++;  // placeholder so the stub terminates: replace with your logic
        }

        out.add(new Token(Token.Kind.END, "", line));
        return out;
    }
}
