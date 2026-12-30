# Stage 3, piece 1: from trees to gates

## Where we are
```
full_adder.vhd --lexer--> tokens --parser--> Design (trees) --netlist--> gates --> ... --> circ_full_adder.c
                                                            ^^^^^^^^^ you are here
```
The parser gave us one tree per assignment. The emulator doesn't run trees, it runs **gates**, each in one lane. So we flatten the trees into a numbered list of gates: the **netlist**.

## What a netlist looks like
`Netlist.toString()` prints one node per line:
```
n0 = in a           input pins come first
n1 = in b
n2 = in cin
n3 = xor n0 n1      x    <= a xor b
n4 = xor n3 n2      sum  <= x xor cin
n5 = and n0 n1      \
n6 = and n2 n3       >   cout <= (a and b) or (cin and x)
n7 = or n5 n6       /
out sum = n4
out cout = n7
```
The one idea to get: **a node's number is a wire.** `and n0 n1` means "an AND gate whose inputs are the wires coming out of node 0 and node 1". No pointers and no tree, just numbers into a list. That's close to how the emulator thinks: lanes, and routes between them.

## What's in `src/Netlist.java` (all given except one method)
| Part | What it is |
|---|---|
| `Node` | one entry: `op` ("in", "0", "1", "not", "and", ...), up to 2 input wires `a` and `b` (-1 = unused), and `name` for inputs |
| `nodes` | the list. A node's index in it is its number |
| `wires` | a map from signal name to wire: `"a" -> 0`, `"x" -> 3`, `"sum" -> 4` |
| `addInput / addConst / addGate` | append a node and return its number |
| `build(Expr)` | **yours**: add the gates for one tree and return the wire of its result |
| `fromDesign(Design)` | given: adds the inputs, calls `build` for each assignment, records `wires.put(target, result)` |
| `eval(...)` | given: simulates the gates (the test uses it to check the full adder's truth table) |

## Your piece: `build(Expr e)`
Four cases, one per `Expr` kind. Look at `e.kind` and pick one:

| kind | do | return |
|---|---|---|
| VAR | look up `wires.get(e.name)`. **Adds nothing**, the wire exists already | that wire. If it's `null`, throw `IllegalArgumentException` |
| CONST | `addConst(e.name)` | its number |
| NOT | build the child (`e.left`) first | `addGate("not", childWire, -1)` |
| BINARY | build `e.left`, then build `e.right` | `addGate(e.op, leftWire, rightWire)` |

It's the parser in reverse. `parseFactor` called itself to *build* a tree. `build` calls itself to *walk* one. The children come first, because a gate can only use wires that already exist.

Trace for `(a and b) or c`, with a, b, c already n0, n1, n2:
```
build( or )
  build( and )
    build( a )  -> returns 0          (VAR: just a lookup)
    build( b )  -> returns 1
    addGate("and", 0, 1)  -> n3       returns 3
  build( c )    -> returns 2
  addGate("or", 3, 2)     -> n4       returns 4
```
That's 2 gates added and the result is wire 4. The tests check exactly that list.

## Run
```
javac -d out src/*.java test/*.java
java -cp out TestNetlist
```
Starts at `NOT YET (10 failed)`. Do VAR first ("a name adds nothing"), then CONST, NOT, BINARY. The last test builds the real full adder and runs all 8 input combinations through your gates. If that passes, your compiler has turned VHDL into a working adder.

## Think about
1. Why does VAR add no node, but CONST does?
2. `(a and b) or (a and b)` makes two identical AND gates. How could `build` notice and reuse the first one? (That's a later piece: "sharing".)
3. `fromDesign` needs every signal to be assigned *above* where it's used. VHDL doesn't require that: `sum <= x xor cin;` may come before `x <= a xor b;`. What would go wrong, and how could you fix it?
