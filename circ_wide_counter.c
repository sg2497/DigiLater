/*********************************************************************
 * circ_wide_counter.c  --  WideCounterCircuit: 48-bit counter over
 *                          2 words, carry passed between words
 *
 *   if rising_edge(clk) then count <= count + 1;   -- 48 bits
 *
 * Multi-precision addition, like Lab 8: add the low part, then add
 * the carry into the high part. Here each part is a word.
 *
 *   q(23:0)  = word 0 lanes 0-23     q(47:24) = word 1 lanes 32-55
 *
 *   layer 0  word 0: lo = q(23:0) + 1     (ADD LANES(0, 24):
 *                                          lane 24 = carry out)
 *            word 1: q(47:24) passes      (buffers)
 *   layer 1  word 0: lo passes, and lane 26 = q(24) for the blue LED
 *            word 1: hi = q(47:24) + carry  (ADD LANES(32, 56),
 *                    carry = WIRE(24, 32): word 0 -> word 1)
 *
 * Starts at 0x000000FFFFF0, so after 16 clocks (1.6 s) the low word
 * wraps, the carry crosses into word 1 and blue (q(24)) turns on.
 * Console: s shows Q as word1:word0, l shows every layer, r restarts.
 * LEDs: red = q(0), green = q(1), blue = q(24). Scope: PTB7 = clock.
 *********************************************************************/
#include "circuits.h"

static const GpioPin Pins[] = {
    PIN_OUT(0,  B,  8, GPIO_ACTIVE_LOW),                /* red   = q(0)     */
    PIN_OUT(1,  B,  9, GPIO_ACTIVE_LOW),                /* green = q(1)     */
    PIN_OUT(26, B, 10, GPIO_ACTIVE_LOW),                /* blue  = q(24)    */
    PIN_OUT(CLOCK_LANE, B, 7, 0),                       /* clock (scope)    */
};

/* layer 0 */
static const RouteGroup L0W0A[] = { BUS(0, 0, 24) };    /* lo            */
static const RouteGroup NoRoutes[] = { { 0, 0, 0 } };
static const RouteGroup L0W1[]  = { BUS(32, 32, 24) };  /* hi passes     */
/* layer 1 */
static const RouteGroup L1W0[]  = { BUS(0, 0, 24), WIRE(32, 26) };
static const RouteGroup L1W1A[] = { BUS(32, 32, 24) };  /* hi            */
static const RouteGroup L1W1B[] = { WIRE(24, 32) };     /* carry, word 0 -> word 1 */

static const Layer Layers[] = {
    {   /* layer 0, word 0: lo + 1 */
        .opMasks  = { [OP_ADD] = LANES(0, 24) },
        ROUTE_A(L0W0A),
        ROUTE_B(NoRoutes),
        .tieMaskB = LANE(0), .tieValB = LANE(0),        /* B = 1         */
    },
    {   /* layer 0, word 1: hi passes */
        .opMasks  = { [OP_AND] = LANES(32, 55) },
        ROUTE_A(L0W1),
        ROUTE_B(L0W1),
    },
    {   /* layer 1, word 0: lo passes, q(24) copied to lane 26 */
        .opMasks  = { [OP_AND] = LANES(0, 23) | LANE(26) },
        ROUTE_A(L1W0),
        ROUTE_B(L1W0),
    },
    {   /* layer 1, word 1: hi + carry */
        .opMasks  = { [OP_ADD] = LANES(32, 56) },
        ROUTE_A(L1W1A),
        ROUTE_B(L1W1B),
    },
};

static const Signal Signals[] = {
    OUT_SIG("low", 0, 24), OUT_SIG("q24", 26, 1),
};

const Circuit WideCounterCircuit = {
    .name        = "48-bit counter, 2 words (carry word 0 -> word 1)",
    PINS(Pins),
    SIGNALS(Signals),
    WIDE_LAYERS(Layers, 2),
    .stateMask   = { LANES(0, 23), LANES(32, 55) },
    .stateReset  = { 0x00FFFFF0u, 0 },
    .clockDiv    = 10,              /* 0.1 s per clock         */
};
