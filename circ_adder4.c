/*********************************************************************
 * circ_adder4.c  --  Adder4Circuit: 4-bit adder, 1 layer (native ADD)
 *
 *   sum(4 downto 0) <= ('0' & a) + ('0' & b);
 *
 *   lanes     0-3              4          5-7
 *   word0     a(3:0)           b(0)       b(3:1)     (b = lanes 4-7)
 *   layer 0   sum(3:0)         cout       -          <- OutputWord
 *
 *   One ADD field = LANES(0, 4): lanes 0-3 add, lane 4 = carry out.
 *   A = a (lanes 0-3), B = b moved down to lanes 0-3.
 *   Compare: the gate-level full adder needs 3 layers for ONE bit.
 *
 *   Inputs from the console (hex: b is the high digit, a the low):
 *     i 35 -> 5 + 3 = OUT 0x08      i FF -> 15 + 15 = OUT 0x1E
 *   LEDs: red = sum(0), green = sum(1), blue = sum(2).
 *********************************************************************/
#include "circuits.h"

static const GpioPin Pins[] = {
    PIN_OUT(0, B,  8, GPIO_ACTIVE_LOW),                 /* red   = sum(0) */
    PIN_OUT(1, B,  9, GPIO_ACTIVE_LOW),                 /* green = sum(1) */
    PIN_OUT(2, B, 10, GPIO_ACTIVE_LOW),                 /* blue  = sum(2) */
};

static const RouteGroup L0A[] = { BUS(0, 0, 4) };       /* a            */
static const RouteGroup L0B[] = { BUS(4, 0, 4) };       /* b -> 0-3     */

static const Layer Layers[] = {
    {   /* layer 0: sum = a + b, cout in lane 4 */
        .opMasks = { [OP_ADD] = LANES(0, 4) },
        ROUTE_A(L0A),
        ROUTE_B(L0B),
    },
};

static const Signal Signals[] = {
    IN_SIG("a", 0, 4), IN_SIG("b", 4, 4),
    OUT_SIG("sum", 0, 4), OUT_SIG("cout", 4, 1), OUT_SIG("total", 0, 5),
};

const Circuit Adder4Circuit = {
    .name = "4-bit adder a+b (native ADD, i = ba hex)",
    PINS(Pins),
    SIGNALS(Signals),
    LAYERS(Layers),
};
