# Future implemented changes

Work that is designed, and partly written and tested, but **not in the build**. The live code in the main folder doesn't use anything here. Pick it up in a later build.

Status as of 2026-12-14:

| Item | State |
|---|---|
| New route format (rotate + destination mask + byte offset) | asm written and tested |
| History buffer (routes from any earlier layer) | asm written and tested |
| ROM op | asm written and tested |
| PACK / WIRE_AGO / BUS_AGO macros, `CIRCUIT_WORDS` | header written, compile-checked |
| main.c changes (history buffer, load-time check, `l`) | not written |
| Circuit file updates and RomLights demo | not written |
| README | not written |

Files in this folder:

| File | What it is |
|---|---|
| `EmulatorCore_speed.s` | New `EvalLayers` + `RouteWord` (history buffer, rotate routes, ROM op). Replaces `EmulatorCore.s` |
| `circuits_speed.h` | Matching header: new `RouteGroup`, `Rom`, 72-byte `Layer`, the macros. Replaces `circuits.h` |
| `test_speed_asm.py` | Emulator test (keystone + unicorn): asm vs a Python reference |

---

## Why: speed

The goal is to get a tiny CPU into the microsecond range. Per tick, the emulator costs about

```
time ≈ slices × ~35  +  routes × ~19  +  ops used × ~7     (instructions)
```

Routing is the biggest term. These changes attack it in four ways.

| Version | Full adder (instructions) | Tiny CPU (estimate) |
|---|---|---|
| Single-word, before multi-word | 420 | — |
| Current build (multi-word) | 541 | ~100 µs |
| New route format only, same circuit | **423** (measured) | ~80 µs |
| + no buffers, packed wires, ROM op | lower (not measured yet) | ~40–60 µs |
| + straight-line compiled asm (compiler backend) | — | ~5–10 µs |

---

## 1. New route format: rotate + destination mask

**Current build** (`{mask, int16 shift, uint16 srcWord}`): mask the **source**, then shift. The asm needs a sign test and a branch (LSLS or LSRS), plus `srcWord × 4` to find the word. That's about 19 instructions per route.

**New format:**
```c
typedef struct {
    uint32_t mask;    /* DESTINATION lanes                       +0 */
    uint16_t rot;     /* rotate right 0..31                      +4 */
    int16_t  offset;  /* source word - this slice's word, bytes  +6 */
} RouteGroup;
```
asm per route (no branches):
```
LDR  R2,[R1,#4]     ; rot | offset << 16
ASRS R7,R2,#16      ; signed byte offset
LDR  R7,[R0,R7]     ; source word (any word, any earlier layer)
RORS R7,R7,R2       ; RORS uses the low byte of R2 = rot
LDR  R2,[R1,#0]     ; destination mask
ANDS R7,R7,R2
ORRS R3,R3,R7
```
- A rotate wraps bits around instead of losing them, so "rotate right 29" is the same as "shift left 3". One instruction covers both directions.
- The wrapped bits are junk, but the mask is now the **destination** lanes, so the junk is ANDed away.
- Example, move a from lane 0 to lane 3: old `{mask 0b0001, shift +3}`, new `{mask 0b1000, rot 29}`.
- The offset is pre-multiplied (bytes, relative to the slice's own output word), so the asm does no index math.
- Result: about 11 instructions per route instead of about 19.

## 2. Packed wires

Because the mask is the destination, **every wire that moves by the same amount from the same word fits in one RouteGroup.**

```c
PACK(mask, by)            // all lanes in mask take the lane `by` below them
PACK_AGO(mask, by, ago)
```
Example: the 4-bit counter, layer 0, B input. Lanes 0, 2 and 3 all stay put:
```c
// before: 5 routes
{ WIRE(0,0), WIRE(0,1), WIRE(2,2), WIRE(3,3), WIRE(0,4) }
// after: 3 routes
{ PACK(LANE(0) | LANES(2,3), 0), WIRE(0,1), WIRE(0,4) }
```
`BUS` is a special case of packing, where adjacent lanes move together. Later, the compiler should pack automatically: group wires by (source word, source layer, rotation) and OR their masks.

## 3. History buffer: no pass-through buffers

**Current build:** a layer can only read the previous layer (ping-pong cur/next). Any signal needed later must be copied through every layer in between with an AND buffer.

**New:** every layer's output is kept:
```
hist = [ word0 vector | layer 0 | layer 1 | ... ]     each = W words
```
- The slices are one flat list, and slice k writes `hist[W + k]`. The asm needs **no layer or word counter** (j is gone from the stack). Registers: R4 = slice, R8 = end, R9 = W×4, R11 = out pointer.
- An ifMask skip copies `out[-W]`, the same word one layer back.
- Routes reach back with `WIRE_AGO(src, dst, ago)` / `BUS_AGO(...)`. ago 1 = previous layer (= `WIRE`), ago 2 = the one before, ago = layer + 1 = the word0 vector.
- The offset is computed at compile time: `(srcWord - dstWord - ago × CIRCUIT_WORDS) × 4`. So a multi-word circuit file **must** `#define CIRCUIT_WORDS n` before `#include "circuits.h"`. `LAYERS(l)` then uses it too, and `WIDE_LAYERS` goes away.
- RAM: (layers + 1) × words × 4 bytes. Cap `MAX_HISTORY` = 128 words (512 B).
- Only the **last** layer still has to gather the outputs and next-state lanes, because pins and Q read the last vector.

Full adder without buffers:
```
          lane 0          lane 1
word0     a               b               cin = lane 2
layer 0   x = a^b         c1 = a&b
layer 1   sum = x^cin     c2 = x&cin      cin via WIRE_AGO(2, 0, 2), WIRE_AGO(2, 2, 2)
layer 2   sum (pass)      cout = c1|c2    c1 via WIRE_AGO(1, 1, 2)
```

## 4. ROM op

```c
typedef struct {
    const uint32_t   *table;     /* addrMask + 1 entries             +0  */
    const RouteGroup *addr;      /* routes that build the address    +4  */
    uint32_t          addrCount; /*                                  +8  */
    uint32_t          addrMask;  /* table size - 1 (power of 2)      +12 */
} Rom;
```
- `OP_ROM` = 6, so `opMasks[7]`. The Layer gains `const Rom *rom` at +68, giving a 72-byte Layer.
- `out |= table[route(addr) & addrMask] & opMasks[OP_ROM]`. Table entries hold the data already in its output lanes.
- The address has its own routes, so it doesn't use up any A/B lanes.
- Cost: about 15 instructions plus the address routes, whatever the table size. As gates, a 16×8 ROM is about 360 gates in about 8 layers.
- Needed for the tiny CPU's program memory. A RAM op (read/write table in RAM) is the same idea, for data memory.

Planned demo `circ_rom_lights.c`, in one layer:
```c
static const uint32_t Colors[16] = { R, R|G, G, G|B, B, B|R, R|G|B, 0, ... };  // lanes 8-10
static const RouteGroup Addr[] = { BUS(0, 0, 4) };            // address = q
static const Rom Lights = { Colors, ROM_ADDR(Addr), .addrMask = 0xF };
// layer 0: [OP_ADD] = LANES(0,4) (q+1, B tied 1), [OP_ROM] = LANES(8,10), .rom = &Lights
// stateMask LANES(0,3), clockDiv 25; pins: lanes 8,9,10 -> red, green, blue
```

---

## Still to do when this is picked up

1. Copy `EmulatorCore_speed.s` → `EmulatorCore.s` and `circuits_speed.h` → `circuits.h`.
2. `main.c`:
   - Replace `Vec[2*MAX_WORDS]` with `Hist[MAX_HISTORY]`; `FirstVector` fills `Hist[0..W-1]`.
   - `EvalLayers(layers, layerCount, W, Hist)` now returns the last vector.
   - `l` prints the history rows directly (no re-evaluation).
   - STATIC_CHECKs: `sizeof(Layer)==72`; offsets ADD 20, ROM op 24, routeA 28, routeB 36, tieA 44, tieB 52, ifMask 60, rom 68; RouteGroup rot 4, offset 6; Rom offsets 0/4/8/12.
   - Load-time check (`CheckCircuit`): (layerCount+1)×W ≤ MAX_HISTORY; every route of slice k (A, B and ROM addr) has source index `W + k + offset/4` with 0 ≤ src < start of its own layer; OP_ROM lanes need a `rom`. On failure, print `bad circuit: layer N` and don't evaluate.
3. Circuit files:
   - `circ_wide_counter.c`: add `#define CIRCUIT_WORDS 2` before the include; `WIDE_LAYERS` → `LAYERS`; `NoRoutes {0,0,0}` stays valid.
   - Repack the counter (above) and full adder; remove the full adder's buffers.
   - Add `circ_rom_lights.c`, plus its `extern`, its `CircuitList` entry and the Keil project entry.
4. Tests:
   - `test_speed_asm.py`: already passes 4,000 random cases (1–8 words, history routes, ROM, ADD, if-mask; checks every history slot, no write past the end, R4–R11 and SP preserved).
   - Then run the host simulation of all circuits through main.c, and count instructions before and after.
5. README: route format, PACK/AGO macros, history buffer, ROM op, 72-byte Layer, cost table.
6. The **compiler** must emit the new format: destination masks, rot, byte offsets, CIRCUIT_WORDS, auto-packing, AGO routes instead of buffers, and ROMs for `case` tables / constant arrays.

## After that (bigger speedup)

**Straight-line compiled asm:** the compiler emits Thumb code per circuit instead of tables (`LDR mask; ANDS; RORS; ORRS`, constants baked in, unused ops not emitted). That's about 5× faster than the table interpreter. The PIT ISR would also need precomputed port masks instead of the pin loop, and the evaluation moved into the ISR, for ticks of about 10 µs.
