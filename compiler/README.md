# vhdl2circ: a VHDL compiler for the KL05 FPGA emulator (Java)

It reads a hardware description in VHDL and writes a `circ_xxx.c` file for the emulator:

```
full_adder.vhd  -->  vhdl2circ  -->  circ_full_adder.c  -->  Keil build  -->  KL05
```

You write it, one stage at a time. Each stage has a lesson in `lessons/`, a stub in `src/` and a test in `test/`. Push your work and I review it.

## Layout
```
compiler/
  src/         the compiler (Token, Lexer, Parser, Netlist, ...)
  test/        one test program per stage (TestLexer, TestParser, TestNetlist, ...)
  examples/    .vhd files used by the tests
  lessons/     what each stage does and how to think about it
  out/         compiled .class files (not in git)
```

## Build and run (no Maven needed)
You only need a JDK (e.g. Temurin 21 from https://adoptium.net). From this `compiler` folder, in PowerShell:
```
javac -d out src/*.java test/*.java
java -cp out TestLexer
java -cp out TestParser
java -cp out TestNetlist
java -cp out Main examples/full_adder.vhd     (prints what the parser found)
```
IntelliJ or VS Code: open the `compiler` folder. VS Code picks up `src` and `test` from `.vscode/settings.json`. In IntelliJ, mark `src` and `test` as source roots, and set the run configuration's working directory to `compiler`.

## Stages
| # | Stage | Turns... | into... | Lesson | Status |
|---|---|---|---|---|---|
| 1 | Lexer | VHDL text | tokens | `lessons/01_lexer.md` | done |
| 2 | Parser | tokens | entity, ports, signals, expression trees | `lessons/02_parser.md` | done |
| 3 | Netlist | expression trees | 2-input gates + flip-flops | `lessons/03_netlist.md` | piece 1 in progress |
| 4 | Placement | gates | layers, lanes, routes | | |
| 5 | Writer | layers | a `circ_xxx.c` file | | |

Milestone: `examples/full_adder.vhd` compiles to a circuit whose truth table matches `circ_full_adder.c`.

The first draft (C++, untested, emits an outdated format) is kept for reference in `../old/vhdl2circ_draft.cpp`. We don't build on it.
