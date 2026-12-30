// Step1.java -- grow from the lexer: walk the TOKENS the way Lexer walks characters.
//
// Goal: print every assignment in full_adder.vhd, one per line:
//
//   x <= a xor b
//   sum <= x xor cin
//   cout <= ( a and b ) or ( cin and x )
//
// Same tools as the lexer: a list, an index i, a while loop, and ifs.
//   toks.get(i)        the token at i          (like src.charAt(i))
//   toks.size()        how many tokens         (like src.length())
//   t.kind             NAME, ASSIGN, SEMI, ... (like checking c == ';')
//   t.text             the token's characters  ("x", "xor", ...)
//
// Hint: an assignment is   NAME  ASSIGN  ...tokens...  SEMI
//       When you find an ASSIGN, the target is the token just BEFORE it (i - 1).
//       Then keep going until the SEMI, printing each token's text.
//
// Run (from the compiler folder):
//   javac -d out src/*.java test/*.java
//   java -cp out Step1
import java.nio.file.Files;
import java.nio.file.Path;
import java.util.List;

public class Step1 {
    public static void main(String[] args) throws Exception {
        String src = Files.readString(Path.of("examples", "full_adder.vhd"));
        List<Token> toks = Lexer.lex(src);

        int i = 0;
        while (i < toks.size()) {
            Token t = toks.get(i);

            // TODO: your code

            i++;
        }
    }
}
