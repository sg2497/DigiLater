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
 * 2. Wiring
 *    out |= rotate_right(source, rot) & mask
 *
 * source = any word of any EARLIER layer (or the word0 vector): every
 *          layer's output is kept in a history buffer, so a signal
 *          never has to be copied through layers to stay available.
 * rot    = (source lane - destination lane) mod 32. A rotate moves
 *          bits either way, so the asm needs no sign test.
 * mask   = DESTINATION lanes. Wires that move by the same amount from
 *          the same source word share ONE RouteGroup (packed wires).
 * Don't fill these in by hand: use WIRE / BUS / PACK (section 5).
 *====================================================================*/
#define MAX_WORDS   8               /* up to 256 lanes                   */
#define MAX_HISTORY 128             /* words: (layers + 1) * words <= this */

typedef struct {
    uint32_t mask;    /* destination lanes                      +0 */
    uint16_t rot;     /* rotate right 0..31                     +4 */
    int16_t  offset;  /* source word - this slice's word, bytes +6 */
} RouteGroup;         /* 8 bytes */

/* ROM: out |= table[route(addr) & addrMask] & opMasks[OP_ROM]
 * Table entries hold the data already in its output lanes. */
typedef struct {
    const uint32_t   *table;     /* addrMask + 1 entries (power of 2) +0  */
    const RouteGroup *addr;      /* builds the address word           +4  */
    uint32_t          addrCount; /*                                   +8  */
    uint32_t          addrMask;  /* table size - 1                    +12 */
} Rom;

/*====================================================================
 * 3. Layers: one evaluation step, 32 gates in parallel
 *
 *   if (ifMask && tested bit is not what we want) skip (word unchanged)
 *   A = route(routeA);  A = (A & ~tieMaskA) | (tieValA & tieMaskA)
 *   B = route(routeB);  B = (B & ~tieMaskB) | (tieValB & tieMaskB)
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
 * routes can read any word of any earlier layer, its masks (opMasks,
 * ties, ifMask) are bits of word j. ifMask tests word j of the
 * previous layer, and a skipped slice passes that word through.
 *   Layers[] = { L0 word0, L0 word1, ..., L1 word0, L1 word1, ... }
 *====================================================================*/
#define OP_AND   0
#define OP_OR    1
#define OP_XOR   2
#define OP_NOR   3
#define OP_NAND  4
#define OP_ADD   5
#define OP_ROM   6                  /* lanes filled from the ROM table   */
#define OP_COUNT 7

typedef struct {
    uint32_t          opMasks[OP_COUNT]; /* lanes per op: AND..ADD, ROM   +0  */
    const RouteGroup *routeA;            /* -> A                          +28 */
    uint32_t          routeACount;       /*                               +32 */
    const RouteGroup *routeB;            /* -> B                          +36 */
    uint32_t          routeBCount;       /*                               +40 */
    uint32_t          tieMaskA;          /* lanes of A forced constant    +44 */
    uint32_t          tieValA;           /* their values                  +48 */
    uint32_t          tieMaskB;          /* lanes of B forced constant    +52 */
    uint32_t          tieValB;           /* their values                  +56 */
    uint32_t          ifMask;            /* condition bit(s), 0 = always  +60 */
    uint32_t          ifInvert;          /* 1: run when the bit is 0      +64 */
    const Rom        *rom;               /* for OP_ROM lanes, else 0      +68 */
} Layer;                                 /* 72 bytes */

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

/* Words per layer of the circuit in THIS file. A multi-word circuit
 * must say so before including circuits.h:
 *     #define CIRCUIT_WORDS 2
 *     #include "circuits.h"
 * because route offsets are worked out from it at compile time. */
#ifndef CIRCUIT_WORDS
#define CIRCUIT_WORDS 1
#endif

#define ROUTE_ROT(src, dst)  ((uint16_t)(((int)((src) & 31) - (int)((dst) & 31)) & 31))
#define ROUTE_OFF(src, dst, ago) \
        ((int16_t)(((int)((src) / 32) - (int)((dst) / 32) - (ago) * CIRCUIT_WORDS) * 4))

/* Wiring (RouteGroup entries), global lane numbers. Put each in the
 * slice of dst's word.
 *   WIRE(src, dst)          lane src of the PREVIOUS layer -> lane dst
 *   BUS(src, dst, width)    lanes src..src+width-1 -> dst..dst+width-1
 *                           (must not cross a word edge)
 *   ..._AGO(..., ago)       same, from `ago` layers back:
 *                           ago 1 = previous layer (= WIRE / BUS),
 *                           ago 2 = the layer before that, ...,
 *                           ago = layer number + 1 = the word0 vector
 *                           (inputs + Q). No pass-through buffers.
 *   PACK(mask, by)          every lane in mask (one word) from the lane
 *   PACK_AGO(mask, by, ago) `by` below it in the same word (by < 0:
 *                           above). Many wires, ONE RouteGroup. */
#define WIRE_AGO(src, dst, ago)       { LANE(dst), ROUTE_ROT(src, dst), \
                                        ROUTE_OFF(src, dst, ago) }
#define BUS_AGO(src, dst, width, ago) { LANES((dst), (dst) + (width) - 1), \
                                        ROUTE_ROT(src, dst), ROUTE_OFF(src, dst, ago) }
#define WIRE(src, dst)                WIRE_AGO(src, dst, 1)
#define BUS(src, dst, width)          BUS_AGO(src, dst, width, 1)
#define PACK_AGO(mask, by, ago)       { (mask), (uint16_t)((-(by)) & 31), \
                                        (int16_t)(-(ago) * CIRCUIT_WORDS * 4) }
#define PACK(mask, by)                PACK_AGO(mask, by, 1)

/* Pins:  PIN_IN(lane, A or B, pin, extra flags or 0) */
#define PIN_IN(lane, port, pin, flags)  { (lane), PORT_##port, (pin), GPIO_IN  | (flags) }
#define PIN_OUT(lane, port, pin, flags) { (lane), PORT_##port, (pin), GPIO_OUT | (flags) }

/* Field shortcuts for designated initializers */
#define ROUTE_A(r)           .routeA = (r), .routeACount = COUNT_OF(r)
#define ROUTE_B(r)           .routeB = (r), .routeBCount = COUNT_OF(r)
#define PINS(p)              .pins = (p), .pinCount = COUNT_OF(p)
#define LAYERS(l)            .layers = (l), .layerCount = COUNT_OF(l) / CIRCUIT_WORDS, \
                             .words = CIRCUIT_WORDS
#define ROM_ADDR(r)          .addr = (r), .addrCount = COUNT_OF(r)

/*====================================================================
 * 6. The circuits (one circ_*.c file each, listed in circuits.c)
 *====================================================================*/
extern const Circuit DemoCircuit;       /* 1 layer:  AND / XOR / OR on the RGB LED  */
extern const Circuit FullAdderCircuit;  /* 3 layers: a + b + cin -> sum, cout       */
extern const Circuit CounterCircuit;    /* 4-bit counter with enable                */
extern const Circuit Shift4Circuit;     /* 4-bit shift register with enable         */
extern const Circuit Adder4Circuit;     /* 1 layer: a + b with native OP_ADD        */
extern const Circuit Counter8Circuit;   /* 8-bit counter, 1 layer (OP_ADD)          */
extern const Circuit WideCounterCircuit;/* 48-bit counter over 2 words (Lab 8 carry) */
extern const Circuit RomLightsCircuit;  /* counter + ROM: RGB light show            */

/* Console 'c' cycles through these; the first one runs at reset. */
extern const Circuit *const CircuitList[];
extern const uint32_t       CircuitCount;

/* Tick rate: your Lab 12 Init_PIT_IRQ (LabIO.s), 0.01 s per tick. */

#endif /* CIRCUITS_H */
