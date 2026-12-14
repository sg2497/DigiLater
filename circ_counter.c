/*********************************************************************
 * circ_counter.c  --  CounterCircuit: 4-bit counter, 3 layers + 4 FFs
 *
 *   if rising_edge(clk) and en = '1' then count <= count + 1;
 *
 *   Q (flip-flops) = lanes 0-3 (count), en = InputWord lane 4.
 *   The layers build next = count + 1 in lanes 0-3 of the last layer:
 *     n0 = not q0
 *     n1 = q1 xor q0
 *     n2 = q2 xor (q1 and q0)
 *     n3 = q3 xor (q2 and q1 and q0)
 *
 *   lanes     0          1          2            3            4
 *   word0     q0         q1         q2           q3           en
 *   layer 0   n0 = ~q0   n1 = q1^q0 q2 (pass)    q3 (pass)    c2 = q1&q0
 *   layer 1   n0 (pass)  n1 (pass)  n2 = q2^c2   q3 (pass)    c3 = q2&c2
 *   layer 2   n0 (pass)  n1 (pass)  n2 (pass)    n3 = q3^c3   -
 *
 *   Clock: edge every 50 ticks (0.5 s), enabled while en = 1.
 *   en: PTA5 with pull-up, not inverted: unconnected = count, GND = hold.
 *   Console: i 10 = count, i 0 = hold, e = step one clock, r = reset.
 *   LEDs: red = count(0), green = count(1), blue = count(2).
 *   Scope: PTB7 = clock (lane 31), PTB6 = busy (shell).
 *********************************************************************/
#include "circuits.h"

static const GpioPin Pins[] = {
    PIN_IN (4, A,  5, GPIO_PULLUP),                     /* en               */
    PIN_OUT(0, B,  8, GPIO_ACTIVE_LOW),                 /* red   = count(0) */
    PIN_OUT(1, B,  9, GPIO_ACTIVE_LOW),                 /* green = count(1) */
    PIN_OUT(2, B, 10, GPIO_ACTIVE_LOW),                 /* blue  = count(2) */
    PIN_OUT(CLOCK_LANE, B, 7, 0),                       /* clock (scope)    */
};

/* layer 0: A = q0 q1 q2 q3 q1    B = q0 q0 q2 q3 q0 */
static const RouteGroup L0A[] = { BUS(0, 0, 4), WIRE(1, 4) };
static const RouteGroup L0B[] = { WIRE(0, 0), WIRE(0, 1), WIRE(2, 2), WIRE(3, 3), WIRE(0, 4) };
/* layer 1: A = n0 n1 q2 q3 q2    B = n0 n1 c2 q3 c2 */
static const RouteGroup L1A[] = { BUS(0, 0, 4), WIRE(2, 4) };
static const RouteGroup L1B[] = { WIRE(0, 0), WIRE(1, 1), WIRE(4, 2), WIRE(3, 3), WIRE(4, 4) };
/* layer 2: A = n0 n1 n2 q3       B = n0 n1 n2 c3 */
static const RouteGroup L2A[] = { BUS(0, 0, 4) };
static const RouteGroup L2B[] = { BUS(0, 0, 3), WIRE(4, 3) };

static const Layer Layers[] = {
    {   /* layer 0 */
        .opMasks = { [OP_NAND] = LANE(0), [OP_XOR] = LANE(1), [OP_AND] = LANES(2, 4) },
        ROUTE_A(L0A),
        ROUTE_B(L0B),
    },
    {   /* layer 1 */
        .opMasks = { [OP_AND] = LANES(0, 1) | LANES(3, 4), [OP_XOR] = LANE(2) },
        ROUTE_A(L1A),
        ROUTE_B(L1B),
    },
    {   /* layer 2 */
        .opMasks = { [OP_AND] = LANES(0, 2), [OP_XOR] = LANE(3) },
        ROUTE_A(L2A),
        ROUTE_B(L2B),
    },
};

static const Signal Signals[] = {
    IN_SIG("en", 4, 1),
    OUT_SIG("count", 0, 4),
};

const Circuit CounterCircuit = {
    .name        = "4-bit counter (en = lane 4)",
    PINS(Pins),
    SIGNALS(Signals),
    LAYERS(Layers),
    .stateMask   = { LANES(0, 3) },     /* Q = count               */
    .stateReset  = { 0 },
    .clockDiv    = 50,              /* 0.5 s per clock         */
    .clockEnMask = LANE(4),         /* count while en = 1      */
};
