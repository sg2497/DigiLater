/*********************************************************************
 * circ_counter8.c  --  Counter8Circuit: 8-bit counter, 1 layer + 8 FFs
 *
 *   if rising_edge(clk) and en = '1' then count <= count + 1;
 *
 *   Same job as circ_counter.c, but with native ADD: 1 layer for
 *   8 bits instead of 3 layers of gates for 4 bits.
 *
 *   lanes     0-7          8          9
 *   word0     q(7:0)       -          en
 *   layer 0   q + 1        (carry)    -
 *
 *   ADD field LANES(0, 8): lanes 0-7 add, lane 8 = carry out (unused).
 *   A = q, B = constant 1 (tie lane 0 of B high, no B routes).
 *   Q = lanes 0-7, so the carry is dropped and 255 wraps to 0.
 *
 *   Clock: edge every 10 ticks (0.1 s), enabled while en = 1.
 *   en: PTA5 with pull-up, not inverted: unconnected = count.
 *   Console: i 200 = count, i 0 = hold. LEDs: q(0), q(1), q(2).
 *   Scope: PTB7 = clock (lane 31), PTB6 = busy (shell).
 *********************************************************************/
#include "circuits.h"

static const GpioPin Pins[] = {
    PIN_IN (9, A,  5, GPIO_PULLUP),                     /* en               */
    PIN_OUT(0, B,  8, GPIO_ACTIVE_LOW),                 /* red   = q(0)     */
    PIN_OUT(1, B,  9, GPIO_ACTIVE_LOW),                 /* green = q(1)     */
    PIN_OUT(2, B, 10, GPIO_ACTIVE_LOW),                 /* blue  = q(2)     */
    PIN_OUT(CLOCK_LANE, B, 7, 0),                       /* clock (scope)    */
};

static const RouteGroup L0A[] = { BUS(0, 0, 8) };       /* q            */
static const RouteGroup NoRoutes[] = { { 0, 0 } };      /* B: nothing   */

static const Layer Layers[] = {
    {   /* layer 0: next = q + 1 */
        .opMasks  = { [OP_ADD] = LANES(0, 8) },
        ROUTE_A(L0A),
        ROUTE_B(NoRoutes),
        .tieMaskB = LANE(0), .tieValB = LANE(0),        /* B = 1        */
    },
};

static const Signal Signals[] = {
    IN_SIG("en", 9, 1),
    OUT_SIG("count", 0, 8),
};

const Circuit Counter8Circuit = {
    .name        = "8-bit counter (native ADD, en = lane 9)",
    PINS(Pins),
    SIGNALS(Signals),
    LAYERS(Layers),
    .stateMask   = { LANES(0, 7) },
    .stateReset  = { 0 },
    .clockDiv    = 10,              /* 0.1 s per clock         */
    .clockEnMask = LANE(9),
};
