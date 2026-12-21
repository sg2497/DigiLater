# Building the compiler, step by step

You write the code. Each lesson has:
- a **concept** (README in the lesson folder)
- a **stub** with the function to fill in
- a **test** that tells you when you're done

Push your work and I review it.

| # | Stage | You turn... | into... |
|---|---|---|---|
| 1 | Lexer | VHDL text | tokens |
| 2 | Parser | tokens | entity, ports, signals, expression trees |
| 3 | Netlist | expression trees | 2-input gates + flip-flops |
| 4 | Placement | gates | layers, lanes, routes |
| 5 | Writer | layers | a `circ_xxx.c` file |

Milestone: `full_adder.vhd` compiles to a circuit whose truth table matches `circ_full_adder.c`.

The old `../vhdl2circ.cpp` is an untested draft, for reference only. We don't build on it.

## Java or C++
Every lesson is in Java (`NN_xxx_java/`, the main track) and the early ones also in C++ (`NN_xxx/`). Same tests, same ideas. The compiler only writes text, so the language doesn't matter to the board.

Java setup: install a JDK (e.g. Temurin 21 from https://adoptium.net), then in PowerShell:
```
cd DigiLater\compiler\learn\01_lexer_java
javac *.java
java TestLexer
```

## C++ setup (only if you use the C++ track)
You need a C++ compiler on Windows (Keil only compiles for the board). Easiest options:
- **w64devkit** (one zip, no installer): https://github.com/skeeto/w64devkit/releases. Unzip it, run `w64devkit.exe`, and you get a shell with `g++`.
- or **MSYS2** → `pacman -S mingw-w64-ucrt-x86_64-gcc`
- or Visual Studio's "Desktop development with C++". Use `cl /std:c++17 /EHsc test_lexer.cpp lexer.cpp`.

Work in a clone of the repo so we can both see your code:
```
git clone https://github.com/sg2497/DigiLater
cd DigiLater/compiler/learn/01_lexer
g++ -std=c++17 -Wall test_lexer.cpp lexer.cpp -o test_lexer
./test_lexer
```
When you want a review, commit and push. Partial work is fine.
