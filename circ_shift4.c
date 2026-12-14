/*********************************************************************
 * circ_shift4.c  --  Shift4Circuit: 4-bit shift register, 1 layer + 4 FFs
 *
 *   if rising_edge(clk) and en = '1' then
 *       q <= q(2 downto 0) & din;      -- shift left, din enters at q(0)
 *   end if;
 *
 *   Q (flip-flops) = lanes 0-3, din = InputWord lane 4, en = lane 5.
 *   Each next-state bit is just a wire through a buffer (x AND x):
 *
 *   lanes     0          1          2          3          4      5
 *   word0     q0         q1         q2         q3         din    en
 *   layer 0   din        q0         q1         q2         -      -
 *             (next q0)  (next q1)  (next q2)  (next q3)
 *
 *   Clock: edge every 50 ticks (0.5 s), enabled while en = 1.
 *   din: PTA5, pull-up + active-low: press (short to GND) = 1.
 *   en:  PTA6, pull-up, not inverted: unconnected = shifting.
 *   LEDs: red = q0, green = q1, blue = q2. q3 (serial out): console 's'.
 *   Scope: PTB7 = clock (lane 31), PTB6 = busy (shell).
 *   Console: i 30 shifts in 1s (Q: 1, 3, 7, F), i 20 shifts in 0s,
 *            i 10 holds, e steps one clock.
 *********************************************************************/
#include "circuits.h"

static const GpioPin Pins[] = {
    PIN_IN (4, A,  5, GPIO_PULLUP | GPIO_ACTIVE_LOW),   /* din        */
    PIN_IN (5, A,  6, GPIO_PULLUP),                     /* en         */
    PIN_OUT(0, B,  8, GPIO_ACTIVE_LOW),                 /* red   = q0 */
    PIN_OUT(1, B,  9, GPIO_ACTIVE_LOW),                 /* green = q1 */
    PIN_OUT(2, B, 10, GPIO_ACTIVE_LOW),                 /* blue  = q2 */
    PIN_OUT(CLOCK_LANE, B, 7, 0),                       /* clock (scope)    */
};

/* buffer: same wires on A and B, AND lanes 0-3 */
static const RouteGroup L0[] = { WIRE(4, 0), BUS(0, 1, 3) };

static const Layer Layers[] = {
    {   /* layer 0: next q = q(2 downto 0) & din */
        .opMasks = { [OP_AND] = LANES(0, 3) },
        ROUTE_A(L0),
        ROUTE_B(L0),
    },
};

static const Signal Signals[] = {
    IN_SIG("din", 4, 1), IN_SIG("en", 5, 1),
    OUT_SIG("q", 0, 4), OUT_SIG("q3", 3, 1),
};

const Circuit Shift4Circuit = {
    .name        = "4-bit shift register (din = lane 4, en = lane 5)",
    PINS(Pins),
    SIGNALS(Signals),
    LAYERS(Layers),
    .stateMask   = { LANES(0, 3) },     /* Q = q(3 downto 0)       */
    .stateReset  = { 0 },
    .clockDiv    = 50,              /* 0.5 s per clock         */
    .clockEnMask = LANE(5),         /* shift while en = 1      */
};
