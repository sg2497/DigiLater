# KL05 FPGA Logic Emulator

A tiny "FPGA" that runs on the FRDM-KL05Z (Cortex-M0+). A circuit is described as data in its own `circ_*.c` file, and it is evaluated 32 gates at a time using packed bit lanes. A GPIO + PIT shell gives it real input and output pins and a fixed clock, and a UART console lets you look inside while it runs.

**Emulator v1 features:**
- gates AND/OR/XOR/NOR/NAND plus a native n-bit ADD
- constant ties, conditional layers (if-mask) and flip-flops with clock divide and enable
- up to 8 words = 256 lanes
- two timing modes:
  - **normal** (zero delay): the settled result every tick
  - **unit delay**: one layer per step, so the ripple is visible
- signal names on the console
- a busy pin and a clock pin for the scope, and a `t` key that times each evaluation

Designed but not in the build yet: `future/FUTURE_CHANGES.md` (faster routing, routes from any layer, ROM op). The VHDL compiler is in `compiler/` and comes next.

**Quick start:** build and flash, open a terminal at 9600 baud, then:
- `c` picks a circuit
- `i` sets the inputs
- `w` watches the outputs
- `m` switches to unit-delay mode, so you can see signals move

## How it works

### Lanes and layers
- One 32-bit word holds **32 lanes**, so a single word is 32 gates running in parallel.
- A **layer** is one evaluation step:
  - `opMasks[6]` says which lanes are AND, OR, XOR, NOR, NAND or ADD (in that order).
  - `SolveLayer2(masks, A, B)` computes all five ops on all lanes, keeps each op only on its own lanes, and ORs the results together.
- **Routing** is the wiring between layers:
  - each `RouteGroup {mask, shift, srcWord}` takes `prev[srcWord] & mask` and shifts it (`RouteWord` in `EmulatorCore.s`; the old `RouteLayer1` does the same for one word).
  - A positive shift moves bits left and a negative shift moves them right. The results are ORed into `dst`.
  - Its job is to build the next layer's A and B inputs.
- **Multi-word** (up to 8 words = 256 lanes): see "Multi-word circuits" below.

### The tick shell
```
IN pins --> InputWord --> [ route -> solve ] --> OutputWord --> OUT pins
           (start point)       circuit           (end point)
```
Every PIT channel 0 interrupt (every 0.01 s) is one **tick**: one evaluation of the combinational layers. The **clock** for flip-flops is slower. See "Flip-flops and the clock" below.

1. `PIT_ISR` drives the `OutputWord` that was computed on the **previous** tick onto the OUT pins.
2. `PIT_ISR` samples every IN pin into `InputWord`.
3. `PIT_ISR` sets `TickFlag`. If the flag was still set, `main` missed a tick, so `OverrunCount++`.
4. `PIT_ISR` clears PIT TIF (write 1 to clear).
5. `main` sees `TickFlag`, clears it, runs `EvalCircuit`, and stores the result in `OutputWord`.

Because outputs are written at the start of the next tick, they always change exactly one tick after their inputs, however long the evaluation took. These are registered outputs, like an FPGA's output flip-flops. The ISR stays short and does the same work every time, and the heavy work happens in `main`.

## Files

| File | What it holds |
|---|---|
| `circuits.h` | Types and flags: `GpioPin`, `RouteGroup`, `Layer`, `Circuit`, `PORT_A/B`, `GPIO_IN/OUT/ACTIVE_LOW/PULLUP`, `OP_*` |
| `circuits.c` | `CircuitList[]`: which circuits are built in, in console order |
| `circ_demo.c`, `circ_full_adder.c`, `circ_counter.c`, `circ_shift4.c`, `circ_adder4.c`, `circ_counter8.c`, `circ_wide_counter.c` | One circuit each (`DemoCircuit`, `FullAdderCircuit`, `CounterCircuit`, `Shift4Circuit`, `Adder4Circuit`, `Counter8Circuit`, `WideCounterCircuit`), with signal names |
| `circ_template.c` | Blank circuit to copy (**not** in the build) |
| `main.c` | Init, the per-tick loop, `EvalCircuit`, flip-flops and clock, unit-delay mode, the UART console |
| `EmulatorCore.s` | `EvalLayers` (the whole circuit in one call, used by `main`), plus the older single-layer `SolveLayer2` and `RouteLayer1` |
| `Tick.s` | `GPIO_Init`, `GPIO_ReadInputs`, `GPIO_WriteOutputs`, `PIT_ISR`/`PIT_IRQHandler`, the shared tick variables, `Timing_Init`/`Timer_Now`/`Busy_On`/`Busy_Off` (stopwatch + busy pin) |
| `LabIO.s` | Lab 10/12 routines: `Init_UART0_IRQ`, `UART0_IRQHandler`, queues, `PutChar`, `GetChar`, `CheckChar`, `CharCount`, `GetStringSB`, `PutStringSB`, `PutNumUB`, `PutNumHex`, `DIVU`, `Init_PIT_IRQ` |
| `MKL05Z4.s` | Device EQUates (included with `GET` by every `.s` file) |
| `compiler/` | `vhdl2circ`: VHDL → circuit file compiler, a Java project being built stage by stage (see `compiler/README.md`) |
| `future/` | Designed and tested work not in the build yet: `FUTURE_CHANGES.md` explains it |
| `old/` | `Emulator.s`, `Start.s`, `ProgramTemplate.s` (old startup files) and `main_old.c` (first test `main`). **Not** in the build: they define their own reset, vectors and stack |

Reset, the vector table, the stack, watchdog disable and the 48 MHz / 24 MHz clocks come from the Keil device startup (`startup_MKL05Z4.s`, `system_MKL05Z4.c`). Then `__main` initializes the C globals and calls `main`.

## Describing a circuit (`circuits.h` / `circ_*.c`)

### Pins: the start and end points
```c
typedef struct {
    uint32_t lane;   /* IN: bit of InputWord   OUT: bit of OutputWord   +0  */
    uint32_t port;   /* PORT_A or PORT_B                                +4  */
    uint32_t pin;    /* 0..31                                           +8  */
    uint32_t flags;  /* GPIO_IN or GPIO_OUT, | GPIO_ACTIVE_LOW | GPIO_PULLUP  +12 */
} GpioPin;           /* 16 bytes */
```
- **IN** pins are read every tick into `InputWord` bit `lane`.
- **OUT** pins show `OutputWord` bit `lane`.
- `GPIO_ACTIVE_LOW` inverts the pin. Use it for the RGB LED, and for buttons wired to GND together with `GPIO_PULLUP`.
- Don't use PTB1 or PTB2, which are UART0, or PTA0 and PTA2, which are SWD for the debugger.

### Layers
```c
typedef struct {
    uint32_t          opMasks[6];          /* AND OR XOR NOR NAND ADD     +0  */
    const RouteGroup *routeA; uint32_t routeACount;   /* prev -> A          +24 */
    const RouteGroup *routeB; uint32_t routeBCount;   /* prev -> B          +32 */
    uint32_t tieMaskA, tieValA;            /* constants on A               +40 */
    uint32_t tieMaskB, tieValB;            /* constants on B               +48 */
    uint32_t ifMask, ifInvert;             /* conditional layer            +56 */
} Layer;                                   /* 64 bytes */
```
`EvalLayers` (in `EmulatorCore.s`, called by `EvalCircuit` in `main.c`) runs the layers in order, **route → tie → solve**:
```
word = InputWord
for each layer:
    A = route(word, routeA);  A = (A & ~tieMaskA) | (tieValA & tieMaskA)
    B = route(word, routeB);  B = (B & ~tieMaskB) | (tieValB & tieMaskB)
    word = AND/OR/XOR/NOR/NAND lanes of A,B  |  ADD fields of A + B
OutputWord = word
```
- Each layer sees only the previous layer's output. Layer 0 sees the inputs.
- **Buffer / pass-through:** route a bit into both A and B of an AND lane, since x AND x = x.
- **NOT:** route the bit into both A and B of a NAND lane, since x NAND x = not x.
- **Constant 0 or 1 into a gate:** set the bit in `tieMask` and give its value in `tieVal`.
- **Native ADD (`OP_ADD`):** a run of adjacent ADD lanes is one adder field, added with a single CPU `ADDS`.
  - The **top** lane of each field is its carry out; the lanes below are the operand bits (lowest lane = LSB). `LANES(0, 4)` = a 4-bit add in lanes 0–3, carry out in lane 4.
  - In asm: `in = m & (m >> 1)` (every ADD lane except the tops), then `out |= ((A & in) + (B & in)) & m`. The tops' inputs are forced to 0, so a field's carry stops in its top lane and never leaks into the next field. Several fields in one layer all add in the same `ADDS`.
  - **Constant:** `q + 1` = route q into A, tie lane 0 of B to 1 (`circ_counter8.c`).
  - **Carry in:** give the field one extra bottom lane and put cin on both A and B there (cin + cin carries exactly cin into the next lane).
  - **Subtract:** A + NOT B + 1: make NOT B with NAND in the layer before, and use a bottom lane tied to 1 on A and B as the +1.
  - Cost: 8 instructions per layer for every adder in it, versus 3 layers of gates for each bit of a ripple adder.
- **If-mask (conditional layer):** before the layer runs, `EvalLayers` does `TST word, ifMask`.
  - The layer runs only if the bit is 1, or 0 when `ifInvert` = 1.
  - Otherwise the layer is skipped and the word passes through unchanged.
  - `ifMask` = 0 means the layer always runs.
  - A conditional layer must keep its values in the same lanes (shift 0).

### Circuit
```c
typedef struct {
    const char    *name;
    const GpioPin *pins;   uint32_t pinCount;
    const Layer   *layers; uint32_t layerCount;
    uint32_t words;                          /* words per layer (0 = 1)      */
    uint32_t stateMask[8], stateReset[8];    /* flip-flop lanes, reset value, per word */
    uint32_t clockDiv;                       /* ticks per clock edge         */
    uint32_t clockEnMask, clockEnInvert;     /* clock enable (TST InputWord) */
    const Signal *signals; uint32_t signalCount;   /* console names (optional) */
} Circuit;
```

### Signal names
Each circuit can name its inputs and outputs, and then every `IN=/OUT=` line on the console also prints them:
```c
static const Signal Signals[] = {
    IN_SIG("a", 0, 4), IN_SIG("b", 4, 4),               /* name, lowest lane, width */
    OUT_SIG("sum", 0, 4), OUT_SIG("cout", 4, 1),
};
... SIGNALS(Signals), ...
```
```
IN=0x00000035 OUT=0x00000008  a=5 b=3 | sum=8 cout=0 total=8
```
- IN signals come from `InputWord`; OUT signals come from `OutputWord`, so state lanes show Q.
- Multi-lane signals print as one decimal number.
- Lanes 0–31 only.

### Multi-word circuits
A circuit can be `words` = 1..8 words wide, so up to 256 lanes. Lane n is bit n%32 of word n/32. It works like multi-precision arithmetic (Lab 8): the same operation, looped over the words.

- **Slices:** each layer is `words` Layer structs in a row. Slice j computes word j of that layer's output: `Layers[] = { L0 word0, L0 word1, L1 word0, L1 word1, ... }`. Use `WIDE_LAYERS(Layers, 2)` instead of `LAYERS(Layers)`.
- **Routes cross words:** `RouteGroup` is `{ uint32_t mask; int16_t shift; uint16_t srcWord; }`, still 8 bytes. `WIRE(24, 32)` takes lane 24 (word 0, bit 24) into lane 32 (word 1, bit 0). Put a route in the slice of its **destination** word. A `BUS` can't cross a word edge.
- **Masks are per word:** `LANE(n)` and `LANES(lo, hi)` use n%32, so you can write global lane numbers (`LANES(32, 55)`) in word 1's slice. ifMask tests the slice's own word.
- **State:** `stateMask[j]` / `stateReset[j]` per word, and `Q` is an array. Inputs and pins only use word 0; the other words start each tick as just their Q.
- **Asm:** `EvalLayers(layers, layerCount, words, vec)` keeps two vectors, cur and next, in one buffer. For each layer it loops j over the words, writes next[j], then swaps the two pointers (ping-pong, nothing copied). R10/R11 hold cur/next, j sits in a stack slot. Returns a pointer to the result vector.
- **Wide ADD:** an ADD field can't cross a word, so chain them like Lab 8's ADDS/ADCS: word 0 adds with its carry in a top lane, then the next layer adds that carry (`WIRE(24, 32)`) into word 1. See `circ_wide_counter.c`.
- **Cost:** about 30% more than the old single-word version (it loads each route's source word and keeps j on the stack). The full adder went from 420 to 541 instructions.
- `s` and `l` print vectors highest word first: `00000001:00FFFFFF` = word 1 : word 0.

### Timing modes: normal vs unit delay (`m`)
- **Normal (zero delay)**: every tick runs *all* layers, so the outputs are always the settled result. It's like a functional simulation, or an FPGA where you only see the final values.
- **Unit delay**: every layer acts like one gate delay. Each step, every layer computes from what the layer before it held on the **previous** step. An input change moves one layer per step, so you can watch the ripple, and any glitches, reach the outputs. It's like a timing simulation.
  - `Stage[i]` holds layer i's current output. A step updates the layers last-to-first, so each one still sees the old value of the layer before it, and they all step "at the same instant".
  - `d` sets ticks per step. Default 1 = 10 ms; `d` then `32` = 0.5 s per layer, which is slow enough to watch on the LEDs.
  - `l` shows every stage, meaning the signals in flight. `w` prints each change as it ripples.
  - Example, full adder, `i 0`, then `m`, then `i 7` (a=b=cin=1). Output 0 → 0 → 3: the result takes 3 steps, one per layer.
- **Setup-time violations, on purpose:** a clock edge latches whatever the last layer holds right then. If the clock period is shorter than layers × step, the flip-flops catch values that haven't arrived. Counter (3 layers) with `m`, then `k` then `2`: it counts 1 1 2 2 3 3… instead of 1 2 3 4. In normal mode it counts correctly at any clock. That's why real designs have an Fmax.
- Up to 16 layers. `r` and `c` re-settle the stages (the mode stays on until you press `m` again).

### Flip-flops and the clock
- **The tick** is one PIT interrupt (0.01 s). Each tick evaluates all layers once.
- **The clock** has an edge every `clockDiv` ticks. The flip-flops (the state word **Q**) only change on a clock edge.
- The state lanes (`stateMask`) do two jobs:
  - in **word0** (what layer 0 reads) they hold the current state **Q**
  - in the **last layer** they hold the next state **D**

Every tick:
```
word0 = (InputWord & ~stateMask) | (Q & stateMask)     inputs + current state
out   = EvalLayers(word0)                              next state + outputs
clock edge (every clockDiv ticks) and clock enabled (TST InputWord, clockEnMask):
        Q = out & stateMask                            all flip-flops at once
OutputWord = (out & ~stateMask) | (Q & stateMask)      pins show Q
```
Input pins must not use state lanes. Feedback, such as `count <= count + 1`, works because it goes through Q.
Every field is 32 bits, so there's no padding. If you change `GpioPin`, update the matching `GPIOPIN_*` EQUs in `Tick.s`.

### Circuit file format
One circuit per file, always in the same four blocks. `circ_shift4.c` is a complete example; `circ_template.c` is a blank one.

```c
/* header comment: the VHDL it implements + a lane table, one row per word */
#include "circuits.h"

static const GpioPin Pins[] = {                     /* 1. pins         */
    PIN_IN (4, A, 5, GPIO_PULLUP | GPIO_ACTIVE_LOW),  /* din -> lane 4 */
    PIN_OUT(0, B, 8, GPIO_ACTIVE_LOW),                /* lane 0 -> red */
};

static const RouteGroup L0[] = { WIRE(4, 0), BUS(0, 1, 3) };   /* 2. wiring */

static const Layer Layers[] = {                     /* 3. layers       */
    { .opMasks = { [OP_AND] = LANES(0, 3) }, ROUTE_A(L0), ROUTE_B(L0) },
};

const Circuit Shift4Circuit = {                     /* 4. the circuit  */
    .name = "4-bit shift register",
    PINS(Pins), LAYERS(Layers),
    .stateMask = LANES(0, 3), .clockDiv = 50, .clockEnMask = LANE(5),
};
```
- Tables are `static`, so every file can call them `Pins`, `L0A`, `Layers` without clashing. Only the `Circuit` is global.
- Designated initializers (`.field = ...`) mean fields you leave out are 0: no ifMask, no ties, no flip-flops. This needs **C99 mode** in Keil.
- Helper macros (end of `circuits.h`):

| Macro | Means |
|---|---|
| `LANE(n)` | mask with bit n |
| `LANES(lo, hi)` | mask with bits lo..hi |
| `WIRE(src, dst)` | route bit `src` of the previous word to lane `dst` |
| `BUS(src, dst, w)` | route bits `src..src+w-1` to lanes `dst..dst+w-1` |
| `PIN_IN(lane, A/B, pin, flags)`, `PIN_OUT(...)` | a `GpioPin` |
| `ROUTE_A(arr)`, `ROUTE_B(arr)`, `PINS(arr)`, `LAYERS(arr)` | pointer + `COUNT_OF` count, so counts never go stale |

### Adding a circuit
1. Copy `circ_template.c` to `circ_<name>.c` and fill it in. Plan the lane table first.
2. Add the file to the Keil project (Source Group 1).
3. Add `extern const Circuit <Name>Circuit;` to `circuits.h`.
4. Add `&<Name>Circuit` to `CircuitList[]` in `circuits.c`. The console's `c` key cycles through the list; the first entry runs at reset.

### Built-in circuits
**DemoCircuit** (1 layer)

| Pin | Dir | Lane | Meaning |
|---|---|---|---|
| PTA5 | IN (pull-up, active-low) | 0 | in0 |
| PTA6 | IN (pull-up, active-low) | 1 | in1 |
| PTB8 red | OUT (active-low) | 0 | in0 AND in1 |
| PTB9 green | OUT (active-low) | 1 | in0 XOR in1 |
| PTB10 blue | OUT (active-low) | 2 | in0 OR in1 |

**FullAdderCircuit** (3 layers): inputs a, b and cin on lanes 0–2 (PTA5, PTA6, PTA7). Outputs are sum on lane 0 (green) and cout on lane 1 (red).

| Layer | lane 0 | lane 1 | lane 2 |
|---|---|---|---|
| 0 | x = a ^ b | c1 = a & b | pass cin |
| 1 | sum = x ^ cin | pass c1 | c2 = x & cin |
| 2 | pass sum | cout = c1 \| c2 | – |

Truth table (input → output word): 0→0, 1→1, 2→1, 3→2, 4→1, 5→2, 6→2, 7→3.

**Adder4Circuit** (1 layer, native ADD): `i` with two hex digits, b high and a low. `i 35` → OUT 0x08 (5 + 3), `i FF` → 0x1E (15 + 15, lane 4 = carry). LEDs show sum(2:0).

**Counter8Circuit** (1 layer + 8 flip-flops, native ADD): the counter again, 8 bits wide in one layer. A = q, B = constant 1. Clock every 10 ticks (0.1 s), en = lane 9 (PTA5, pull-up; console `i 200` counts, `i 0` holds). LEDs q(2:0), PTB7 clock. OUT lane 8 shows the adder's carry out (not a flip-flop).

**WideCounterCircuit** (2 layers × 2 words + 48 flip-flops): a 48-bit counter, q(23:0) in word 0 and q(47:24) in word 1 (lanes 32–55). Layer 0 adds 1 to the low word (carry out in lane 24); layer 1 adds that carry into the high word. Starts at 0x000000FFFFF0, so after 16 clocks (1.6 s) the low word wraps and blue (q(24), copied to lane 26) turns on. `s` shows `Q=00000001:00000000` after the carry. LEDs: red q(0), green q(1), blue q(24).

**CounterCircuit** (3 layers + 4 flip-flops): a 4-bit counter, `count <= count + 1` on each clock edge while en = 1.

| Item | Value |
|---|---|
| Q (state) | lanes 0–3 = count, `stateMask` = 0xF |
| en | InputWord lane 4 = PTA5 with pull-up, not inverted, so unconnected = 1 (counting) and shorted to GND = 0 (hold). From the console: `i 10` counts, `i 0` holds |
| clock | `clockDiv` = 50 ticks = 0.5 s, `clockEnMask` = 0x10 |
| LEDs | red = count(0), green = count(1), blue = count(2) |
| layers | incrementer: n0 = not q0, n1 = q1 xor q0, n2 = q2 xor (q1 and q0), n3 = q3 xor (q2 and q1 and q0) |

**Shift4Circuit** (1 layer + 4 flip-flops): `q <= q(2 downto 0) & din` on each clock edge while en = 1.

| Item | Value |
|---|---|
| Q (state) | lanes 0–3 = q(3 downto 0), `stateMask` = 0xF |
| din | lane 4 = PTA5, pull-up + active-low, so shorted to GND = 1 |
| en | lane 5 = PTA6, pull-up, not inverted, so unconnected = shifting |
| clock | `clockDiv` = 50 ticks = 0.5 s, `clockEnMask` = 0x20 |
| LEDs | red = q0, green = q1, blue = q2 (q3 = serial out, see `s`) |
| layer 0 | four buffers: next q0 = din, next q1..q3 = q0..q2 (`WIRE(4,0)`, `BUS(0,1,3)`) |

Console: `i 30` shifts 1s in (Q = 1, 3, 7, F), `i 20` shifts 0s in (E, C, 8, 0), `i 10` holds, `e` steps one clock.

Check the PTA pins against the FRDM-KL05Z header map before wiring. Without wiring, use the console (`i`).

## UART console
9600 baud, 8N1, through the OpenSDA USB serial port. Each command is a single key:

| Key | Action |
|---|---|
| `s` | Status: inputs, outputs, Q and clock period, overrun count, paused or running, input source |
| `i` | Type hex + Enter. The circuit uses that value as its inputs instead of the pins |
| `g` | Go back to GPIO pin inputs |
| `p` | Pause or resume the circuit clock |
| `n` | While paused: run one tick and print `IN`/`OUT` |
| `w` | Watch: print `IN`/`OUT` whenever the output changes |
| `e` | While paused: run ticks up to the next clock edge |
| `r` | Reset the flip-flops (Q = `stateReset`) |
| `k` | Set the clock period in ticks (hex + Enter) |
| `l` | Print every layer's output for the current inputs (unit-delay mode: what each stage holds right now) |
| `c` | Switch to the next circuit in `CircuitList` |
| `t` | Timing: last and worst-case evaluation time (µs, CPU cycles, % of the 10 ms tick), then clears the worst case |
| `m` | Unit-delay mode on/off (each step moves signals one layer) |
| `d` | Ticks per layer step in unit-delay mode (hex + Enter) |
| other | Help |

While you're typing after `i`, ticks aren't evaluated, so the overrun count goes up. That's expected.

## Building (Keil MDK)
1. Project → Manage → Run-Time Environment: tick **Device → Startup**.
2. Source files in the target: `main.c`, `circuits.c`, every `circ_*.c` except `circ_template.c`, `EmulatorCore.s`, `Tick.s`, `LabIO.s`. Nothing from `old/` or `future/`.
3. Options for Target → C/C++: **C99 Mode** ticked (the circuit files use designated initializers).
4. Build, flash, open a terminal at 9600 baud and press `s`.

## Scope pins and timing
| Pin | Shows |
|---|---|
| PTB6 (busy) | High while `main` evaluates the circuit. One pulse per tick (every 10 ms); its **width** is the evaluation time. Set in `Tick.s` (`BUSY_*` EQUs) |
| PTB7 (clock) | Clocked circuits only: `OutputWord` lane 31 (`CLOCK_LANE`) carries the clock, wired with `PIN_OUT(CLOCK_LANE, B, 7, 0)` in `circ_counter.c` and `circ_shift4.c`. It rises on the tick Q changes and is high for the first half of the period |
| PTB8/9/10 | The LEDs, as in each circuit file |

Check PTB6/PTB7 against the FRDM-KL05Z header before probing.

- **Stopwatch:** PIT channel 1 counts down from 0xFFFFFFFF at the 24 MHz bus clock with no interrupt (`Timing_Init`, called after `Init_PIT_IRQ`). `main` reads it (`Timer_Now`) before and after `Tick()`; elapsed = first − second (wraps correctly in unsigned math). µs = cycles / 24, CPU cycles = 2 × bus cycles.
- `t` reports the worst case since the last `t`. Load = max / 239,862 bus cycles per tick. Near 100% the overrun count starts climbing.
- `w` ignores the clock lane, so it only prints when real outputs change. `s` and `n` show the whole word, so `OUT=0x8000000F` means clock high, Q = F.
- With `clockDiv` = 1 the clock lane stays high (a clock edge every tick has no visible low half).

## Interrupts and timing
| Source | Vector / IRQ | Priority | Handler |
|---|---|---|---|
| PIT ch 0 | 38 / 22 | 0 (highest) | `PIT_ISR` (also labelled `PIT_IRQHandler`) |
| UART0 | 28 / 12 | 3 | `UART0_IRQHandler` |

- PIT period = (LDVAL + 1) / bus clock = (239,861 + 1) / 23,986,176 Hz ≈ 0.01 s.
- `TickFlag`, `InputWord`, `OutputWord` and `OverrunCount` are shared between the ISR and `main`, so they're `volatile` in C. Each one is a single 32-bit word, so reads and writes are atomic and no critical section is needed.

## Exam map
| Topic | Where to look |
|---|---|
| GPIO: SIM_SCGC5, PORTx_PCRn MUX=1, PDDR, PDIR, PDOR, PSOR/PCOR, FGPIO | `GPIO_Init`, `GPIO_ReadInputs`, `WritePort` |
| Pull-ups (PE/PS), active-low logic | `GPIO_Init`, the demo pin table |
| PIT: SCGC6, MCR, LDVAL, TCTRL TEN/TIE, TFLG w1c | `Init_PIT_IRQ`, `PIT_ISR` |
| NVIC: IPR, ICPR, ISER; vector numbers | `Init_PIT_IRQ`, `Init_UART0_IRQ` |
| ISR rules: short, clear the flag, preserve registers, shared `volatile` data | `PIT_ISR`, `main` |
| UART0 interrupts and circular queues | `LabIO.s` |
| TST, flags, shifting a bit into C (`LSRS` then `BCC`) | `Tick.s` |
| AAPCS: R0–R3 args, R0 return, R4–R11 callee-saved (R8–R11 via MOV + PUSH), struct offsets | every `.s` called from C, `EvalLayers` |
| Multi-precision (Lab 8 style): loop over words, carry between words | `EvalLayers`, `circ_wide_counter.c` |
| SWAR: many small adds in one `ADDS` | `EL_Add` in `EmulatorCore.s` |
| Timer as a stopwatch (free-running PIT ch1, CVAL) | `Timing_Init`, `Timer_Now`, `t` key |
| Startup: vector table, COP watchdog, MCG clocks, `__main` | `startup_MKL05Z4.s`, `system_MKL05Z4.c` |

## TODO
Done:
- [x] Multiple layers, assembly layer loop (`EvalLayers`).
- [x] Constant ties, if-mask (conditional layers).
- [x] Flip-flops: state word, clock divider, clock enable (TST).
- [x] Native ADD (`OP_ADD`). SUB = A + NOT B + 1.
- [x] Multi-word layers (up to 256 lanes, routes across words).
- [x] Busy pin, `t` stopwatch, clock on lane 31.
- [x] Unit-delay timing mode (`m`, `d`), setup violations visible.
- [x] Signal names on the console.

Next:
- [ ] Run everything on the board (only host-simulated so far: busy/clock pins, `t`, ADD, multi-word, unit delay, names).
- [ ] VHDL compiler `compiler/` (Java; lexer done, parser being grown from it step by step).

Later (see `future/FUTURE_CHANGES.md`):
- [ ] Rotate routes + packed wires, routes from any earlier layer (history buffer), ROM op: asm done and tested.
- [ ] Straight-line compiled asm backend (~5× faster), ISR evaluation for µs ticks.
- [ ] XOR3/MAJ/MUX ops, RAM op, TPM PWM output.
