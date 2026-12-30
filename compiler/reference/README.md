# Reference (not built)

A parser and netlist written by Claude, kept here to look at, not to build on.
Shaurya is growing the compiler from the lexer in `../src/` in his own way, one step at a time.

To try them anyway (from the compiler folder):
```
javac -d out-ref src/Token.java src/Lexer.java reference/src/*.java reference/test/*.java
java -cp out-ref TestParser
java -cp out-ref Main examples/full_adder.vhd
```
