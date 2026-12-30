// Main.java -- run the compiler on a .vhd file.
// For now it stops after the parser and prints what it found.
//
//   java -cp out Main examples/full_adder.vhd
import java.nio.file.Files;
import java.nio.file.Path;

public class Main {
    public static void main(String[] args) throws Exception {
        if (args.length != 1) {
            System.out.println("usage: java -cp out Main <file.vhd>");
            System.exit(1);
        }
        String src = Files.readString(Path.of(args[0]));
        try {
            System.out.print(Parser.parseDesign(src));
        } catch (ParseError e) {
            System.out.println(args[0] + ", " + e.getMessage());
            System.exit(1);
        }
    }
}
