# vhdl2circ: a VHDL compiler for the KL05 FPGA emulator

> **Status: untested draft.** `vhdl2circ.cpp` was written in one pass and has **not been built or run yet**. We'll build it, test it and go through how it works together, one step at a time (see "Lesson plan" below). Don't rely on it yet.

## What it's for
It takes a hardware description written in VHDL plus a pin file, and generates the emulator's `circuits.c`:

```
adder.vhd + adder.pins  -->  vhdl2circ  -->  circuits.c  -->  Keil build  -->  KL05
```

That way you describe a circuit the way you would for a real FPGA, and the tool works out the layers, lanes, masks and routes for you.

## How to use it (once it works)
```
g++ -std=c++17 -O2 -o vhdl2circ vhdl2circ.cpp
vhdl2circ -o ../circuits.c adder.vhd demo.vhd
```
- For each `design.vhd`, the tool reads `design.pins` from the same folder, if that file exists.
- The first circuit listed is the one that runs at reset. The console's `c` key switches between circuits.

### Example design
```vhdl
library ieee;
use ieee.std_logic_1164.all;

entity full_adder is
    port ( a, b, cin : in  std_logic;
           sum, cout : out std_logic );
end entity;

architecture rtl of full_adder is
    signal x : std_logic;
begin
    x    <= a xor b;
    sum  <= x xor cin;
    cout <= (a and b) or (x and cin);
end architecture;
```

### Pin file (like an FPGA constraints file)
```
# port   pin    dir   options
a        PTA5   in    pullup activelow
b        PTA6   in    pullup activelow
cin      PTA7   in    pullup activelow
sum      PTB9   out   activelow      # green LED
cout     PTB8   out   activelow      # red LED
```
- Vector bits are written like `s(3)`.
- PTB1/PTB2 (UART0) and PTA0/PTA2 (SWD) are refused.
- A port with no pin still works through the console: `i` sets inputs and `s` shows outputs.

## Supported VHDL (phase 1: combinational only)
- `entity` with `in` / `out` ports of type `std_logic`, or `std_logic_vector(H downto L)` / `(L to H)`
- `signal` declarations
- Concurrent assignments: `y <= expr;`
- Conditional assignments: `y <= a when c else b;`. The final `else` is required, because without it you'd get a latch.
- Operators: `and or xor nand nor xnor not`, parentheses, `&` (concatenation)
- Literals `'0'`, `'1'` and `"0101"`, plus indexing `s(2)` and slices `s(3 downto 1)`
- Comparisons in conditions: `=` and `/=`

**Not yet:** `process` / `rising_edge` (needs the emulator's state word first, phase 2), `with/select`, `generic`, `component` / `port map`, arithmetic.

## How it works (the pipeline)
| Step | What happens | Where in the code |
|---|---|---|
| 1. Lexer | Turns text into tokens (names, `'1'`, `<=`, …) and drops comments | `lex()` |
| 2. Parser | Turns tokens into an entity, its ports and signals, and a list of assignments | `class Parser` |
| 3. Elaboration | Turns every expression into 2-input gates (AND/OR/XOR/NAND/NOR/NOT), one bit at a time. Folds constants, shares identical gates, finds loops | `class Elaborator`, `class Netlist` |
| 4. Levelize | Gives each gate a layer number: 1 + the deepest of its inputs | `schedule()` |
| 5. Pass-throughs | Adds a buffer (x AND x) in each layer a value skips | `schedule()` |
| 6. Lanes | Places each gate or buffer in a lane (32 max per layer), keeping the same lane where it can so the shift is 0 | `schedule()` |
| 7. Routes and masks | Groups the wires by shift into `RouteGroup {mask, shift}` and builds the opMasks and tie masks | `schedule()` |
| 8. Self-check | Runs every input combination through the gate netlist *and* through the layer tables, and checks they agree | `selfCheck()` |
| 9. Output | Writes the pin tables, routes, layers and `CircuitList` to `circuits.c` | `emitCircuit()` |

## Lesson plan
We'll go through one step per session. Each time: build what's needed, run it on a small example, then look at the code together.
1. Lexer: tokens and comments, tried on a tiny `.vhd` file
2. Parser: recursive descent, the VHDL grammar subset, error messages
3. Netlist: gates, constant folding, sharing (hash-consing)
4. Elaboration: signals, vectors, `when/else` as a mux, loop detection
5. Levelizing and pass-throughs
6. Lane packing and route groups (the link to `RouteLayer1`)
7. Self-check and generating `circuits.c`, then running it on the board
8. Phase 2: state word and `process(clk)`
