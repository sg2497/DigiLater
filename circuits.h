/*********************************************************************
 * circuits.h
 * Circuit description format for the KL05 FPGA logic emulator.
 *
 * A circuit is DATA, not code. Each circuit lives in its own file
 * (circ_*.c) and is listed in circuits.c. See circ_template.c for a
 * blank circuit and README.md ("Circuit file format") for the rules.
 *
 *   IN pins --> InputWord --+                          +--> OUT pins
 *                           |                          |
 *                Q (flip-flops) --> word0 --> layer 0 --> ... --> last layer
 *                ^                                              |
 *                +---------- clock edge: Q = state lanes -------+
 *
 * Words are 32 bits = 32 lanes. One lane = one signal bit.
 * A circuit can be up to MAX_WORDS words wide: lanes 0..32*words-1,
 * lane n = bit n%32 of word n/32. Pins, inputs and the console only
 * see word 0 (lanes 0-31); wider words hold internal signals and state.
 *
 * Struct layouts are fixed: EmulatorCore.s (LAYER_* EQUs) and Tick.s
 * (GPIOPIN_* EQUs) read them by offset, and main.c checks the offsets
 * at compile time. Every field is 32 bits, so there is no padding.
 *
 * Needs C99 (designated initializers): Keil Options for Target ->
 * C/C++ -> "C99 Mode" ticked.
 *********************************************************************/
#ifndef CIRCUITS_H
#define CIRCUITS_H

#include <stdint.h>

/*====================================================================
 * 1. Pins: the circuit's start and end points
 *====================================================================*/
#define PORT_A          0u
#define PORT_B          1u

#define GPIO_IN         0u          /* bit 0 clear: input                    */
#define GPIO_OUT        (1u << 0)   /* bit 0 set:   output                   */
#define GPIO_ACTIVE_LOW (1u << 1)   /* logical 1 = pin low (LEDs, buttons)   */
#define GPIO_PULLUP     (1u << 2)   /* internal pull-up (inputs only)        */

typedef struct {
    uint32_t lane;   /* IN: InputWord bit it feeds; OUT: OutputWord bit it shows  +0  */
    uint32_t port;   /* PORT_A or PORT_B                                          +4  */
    uint32_t pin;    /* 0..31                                                     +8  */
    uint32_t flags;  /* GPIO_IN / GPIO_OUT | GPIO_ACTIVE_LOW | GPIO_PULLUP        +12 */
} GpioPin;           /* 16 bytes */

/*====================================================================
 * 2. Wiring between layers
 *    out |= (prev[srcWord] & mask) << shift   (negative shift = right)
 * The destination word is the slice the route list belongs to.
 *====================================================================*/
#define MAX_WORDS 8                 /* up to 256 lanes                   */

typedef struct {
    uint32_t mask;    /* which bits of the source word      +0 */
    int16_t  shift;   /* + left, - right                    +4 */
    uint16_t srcWord; /* which word of the previous vector  +6 */
} RouteGroup;         /* 8 bytes */

/*====================================================================
 * 3. Layers: one evaluation step, 32 gates in parallel
 *
 *   if (ifMask && tested bit is not what we want) skip (word unchanged)
 *   A = route(prev, routeA);  A = (A & ~tieMaskA) | (tieValA & tieMaskA)
 *   B = route(prev, routeB);  B = (B & ~tieMaskB) | (tieValB & tieMaskB)
 *   out = for each lane: the gate its opMasks bit selects, on A and B
 *
 * Lanes with no op bit set produce 0.
 * Buffer (pass-through): AND with the same bit on A and B.
 * NOT: NAND with the same bit on A and B.
 *
 * OP_ADD: native n-bit adder (one CPU ADDS for all ADD fields).
 *   A field is a run of adjacent ADD lanes, e.g. LANES(0, 4).
 *   Its TOP lane is the carry out: its A/B inputs are ignored.
 *   The lanes below it are the operand bits (lane lo = LSB).
 *     LANES(0, 4):  lanes 0-3 = A + B (4 bits), lane 4 = carry out
 *   Carries can't leak from one field into the next.
 *   Carry in: add one extra bottom lane with cin on BOTH A and B
 *   (cin + cin = carry into the next lane, sum lane = 0).
 *   Subtract: A + NOT B + 1 (NOT B in an earlier layer, bottom lane
 *   tied to 1 on A and B).
 *   In asm: in = m & (m >> 1); out |= ((A & in) + (B & in)) & m
 *   ADD stays inside one word. For a wider add, chain words like
 *   multi-precision math: carry lane of word 0 -> bit 0 of word 1's
 *   adder in the next layer (circ_wide_counter.c).
 *
 * Multi-word circuits: a layer is `words` Layer structs in a row
 * ("slices"). Slice j computes word j of the layer's output; its
 * routes can read any word of the previous vector (srcWord), its
 * masks (opMasks, ties, ifMask) are bits of word j.
 *   Layers[] = { L0 word0, L0 word1, ..., L1 word0, L1 word1, ... }
 *====================================================================*/
#define OP_AND   0
#define OP_OR    1
#define OP_XOR   2
#define OP_NOR   3
#define OP_NAND  4
#define OP_ADD   5
#define OP_COUNT 6

typedef struct {
    uint32_t          opMasks[OP_COUNT]; /* lanes per op: AND..NAND, ADD  +0  */
    const RouteGroup *routeA;            /* prev -> A                     +24 */
    uint32_t          routeACount;       /*                               +28 */
    const RouteGroup *routeB;            /* prev -> B                     +32 */
    uint32_t          routeBCount;       /*                               +36 */
    uint32_t          tieMaskA;          /* lanes of A forced constant    +40 */
    uint32_t          tieValA;           /* their values                  +44 */
    uint32_t          tieMaskB;          /* lanes of B forced constant    +48 */
    uint32_t          tieValB;           /* their values                  +52 */
    uint32_t          ifMask;            /* condition bit(s), 0 = always  +56 */
    uint32_t          ifInvert;          /* 1: run when the bit is 0      +60 */
} Layer;                                 /* 64 bytes */

/*====================================================================
 * 4. Circuit
 *
 * Every tick (PIT, 0.01 s), for each word j (inputs only in word 0):
 *   word0[j] = (InputWord & ~stateMask[j]) | (Q[j] & stateMask[j])
 *   out      = all layers on word0
 *   clock edge (every clockDiv ticks) and clock enabled
 *   (TST InputWord, clockEnMask):  Q[j] = out[j] & stateMask[j]
 *   OutputWord = (out[0] & ~stateMask[0]) | (Q[0] & stateMask[0])
 * So state lanes mean "current state" in word0 and "next state" in
 * the last layer. Input pins must not use state lanes.
 *====================================================================*/
/* Signal names for the console: IN signals are read from InputWord,
 * OUT signals from OutputWord (so state lanes show Q). Lanes 0-31. */
#define SIG_IN  0u
#define SIG_OUT 1u
typedef struct {
    const char *name;
    uint32_t    lane;             /* lowest lane (LSB)                       */
    uint32_t    width;            /* lanes, printed as one decimal number    */
    uint32_t    dir;              /* SIG_IN or SIG_OUT                       */
} Signal;

typedef struct {
    const char    *name;          /* shown on the console                    */
    const GpioPin *pins;          /* IN and OUT pins (lanes 0-31 only)       */
    uint32_t       pinCount;
    const Layer   *layers;        /* layerCount * words slices, in order     */
    uint32_t       layerCount;
    uint32_t       words;         /* words per layer, 1..MAX_WORDS (0 = 1)   */
    uint32_t       stateMask[MAX_WORDS];  /* flip-flop lanes per word        */
    uint32_t       stateReset[MAX_WORDS]; /* Q after reset / console 'r'     */
    uint32_t       clockDiv;      /* ticks per clock edge (0/1 = every tick) */
    uint32_t       clockEnMask;   /* InputWord bit enabling the clock (0 = always) */
    uint32_t       clockEnInvert; /* 1: clock runs while that bit is 0       */
    const Signal  *signals;       /* names for the console (optional)        */
    uint32_t       signalCount;
} Circuit;

/* Clocked circuits (stateMask != 0): the shell writes the clock
 * waveform into this OutputWord lane, high for the first half of each
 * clock period, rising with the edge. Show it with
 * PIN_OUT(CLOCK_LANE, B, 7, 0). Don't use this lane for logic. */
#define CLOCK_LANE  31

/*====================================================================
 * 5. Helpers for writing circuit files
 *====================================================================*/
#define COUNT_OF(x)          (sizeof(x) / sizeof((x)[0]))

/* Lane numbers are global (0..255): lane n = bit n%32 of word n/32.
 * Masks are bits of ONE word, so LANE(35) = bit 3: use it in word 1's
 * slice. LANES(lo, hi) must stay inside one word. */
#define LANE(n)              (1u << ((n) & 31u))
#define LANES(lo, hi)        ((0xFFFFFFFFu >> (31u - ((hi) & 31u))) & \
                              (0xFFFFFFFFu << ((lo) & 31u)))

/* Wiring (RouteGroup entries), global lane numbers
 *   WIRE(src, dst)        lane src of the previous vector -> lane dst
 *   BUS(src, dst, width)  lanes src..src+width-1 -> dst..dst+width-1
 * Put each in the slice of dst's word. A BUS can't cross a word edge. */
#define WIRE(src, dst)       { LANE(src), \
                               (int16_t)((int)((dst) & 31) - (int)((src) & 31)), \
                               (uint16_t)((src) / 32) }
#define BUS(src, dst, width) { LANES((src), (src) + (width) - 1), \
                               (int16_t)((int)((dst) & 31) - (int)((src) & 31)), \
                               (uint16_t)((src) / 32) }

/* Pins:  PIN_IN(lane, A or B, pin, extra flags or 0) */
#define PIN_IN(lane, port, pin, flags)  { (lane), PORT_##port, (pin), GPIO_IN  | (flags) }
#define PIN_OUT(lane, port, pin, flags) { (lane), PORT_##port, (pin), GPIO_OUT | (flags) }

/* Field shortcuts for designated initializers */
#define ROUTE_A(r)           .routeA = (r), .routeACount = COUNT_OF(r)
#define ROUTE_B(r)           .routeB = (r), .routeBCount = COUNT_OF(r)
#define PINS(p)              .pins = (p), .pinCount = COUNT_OF(p)
#define SIGNALS(s)           .signals = (s), .signalCount = COUNT_OF(s)

/* Signal names:  IN_SIG("a", lane, width)  OUT_SIG("sum", lane, width) */
#define IN_SIG(name, lane, width)  { (name), (lane), (width), SIG_IN }
#define OUT_SIG(name, lane, width) { (name), (lane), (width), SIG_OUT }
#define LAYERS(l)            .layers = (l), .layerCount = COUNT_OF(l), .words = 1
#define WIDE_LAYERS(l, w)    .layers = (l), .layerCount = COUNT_OF(l) / (w), .words = (w)

/*====================================================================
 * 6. The circuits (one circ_*.c file each, listed in circuits.c)
 *====================================================================*/
extern const Circuit DemoCircuit;       /* 1 layer:  AND / XOR / OR on the RGB LED  */
extern const Circuit FullAdderCircuit;  /* 3 layers: a + b + cin -> sum, cout       */
extern const Circuit CounterCircuit;    /* 4-bit counter with enable                */
extern const Circuit Shift4Circuit;     /* 4-bit shift register with enable         */
extern const Circuit Adder4Circuit;     /* 1 layer: a + b with native OP_ADD        */
extern const Circuit Counter8Circuit;   /* 8-bit counter, 1 layer (OP_ADD)          */
extern const Circuit WideCounterCircuit;/* 62-bit counter over 2 words (Lab 8 carry) */

/* Console 'c' cycles through these; the first one runs at reset. */
extern const Circuit *const CircuitList[];
extern const uint32_t       CircuitCount;

/* Tick rate: your Lab 12 Init_PIT_IRQ (LabIO.s), 0.01 s per tick. */

#endif /* CIRCUITS_H */
