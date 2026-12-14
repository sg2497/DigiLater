/*********************************************************************
 * circ_full_adder.c  --  FullAdderCircuit: 3 layers, combinational
 *
 *   sum  = a xor b xor cin
 *   cout = (a and b) or (cin and (a xor b))
 *
 *   lanes     0               1               2
 *   word0     a               b               cin
 *   layer 0   x  = a ^ b      c1 = a & b      cin (pass)
 *   layer 1   sum = x ^ cin   c1 (pass)       c2 = x & cin
 *   layer 2   sum (pass)      cout = c1 | c2  -              <- OutputWord
 *
 *   Console (i value -> OUT): 0->0 1->1 2->1 3->2 4->1 5->2 6->2 7->3
 *********************************************************************/
#include "circuits.h"

static const GpioPin Pins[] = {
    PIN_IN (0, A, 5, GPIO_PULLUP | GPIO_ACTIVE_LOW),    /* a    */
    PIN_IN (1, A, 6, GPIO_PULLUP | GPIO_ACTIVE_LOW),    /* b    */
    PIN_IN (2, A, 7, GPIO_PULLUP | GPIO_ACTIVE_LOW),    /* cin  */
    PIN_OUT(0, B, 9, GPIO_ACTIVE_LOW),                  /* sum  -> green */
    PIN_OUT(1, B, 8, GPIO_ACTIVE_LOW),                  /* cout -> red   */
};

/* layer 0: x = a^b, c1 = a&b, pass cin */
static const RouteGroup L0A[] = { WIRE(0, 0), WIRE(0, 1), WIRE(2, 2) };
static const RouteGroup L0B[] = { WIRE(1, 0), WIRE(1, 1), WIRE(2, 2) };
/* layer 1: sum = x^cin, pass c1, c2 = x&cin */
static const RouteGroup L1A[] = { WIRE(0, 0), WIRE(1, 1), WIRE(0, 2) };
static const RouteGroup L1B[] = { WIRE(2, 0), WIRE(1, 1), WIRE(2, 2) };
/* layer 2: pass sum, cout = c1|c2 */
static const RouteGroup L2A[] = { WIRE(0, 0), WIRE(1, 1) };
static const RouteGroup L2B[] = { WIRE(0, 0), WIRE(2, 1) };

static const Layer Layers[] = {
    {   /* layer 0 */
        .opMasks = { [OP_XOR] = LANE(0), [OP_AND] = LANES(1, 2) },
        ROUTE_A(L0A),
        ROUTE_B(L0B),
    },
    {   /* layer 1 */
        .opMasks = { [OP_XOR] = LANE(0), [OP_AND] = LANES(1, 2) },
        ROUTE_A(L1A),
        ROUTE_B(L1B),
    },
    {   /* layer 2 */
        .opMasks = { [OP_AND] = LANE(0), [OP_OR] = LANE(1) },
        ROUTE_A(L2A),
        ROUTE_B(L2B),
    },
};

static const Signal Signals[] = {
    IN_SIG("a", 0, 1), IN_SIG("b", 1, 1), IN_SIG("cin", 2, 1),
    OUT_SIG("sum", 0, 1), OUT_SIG("cout", 1, 1),
};

const Circuit FullAdderCircuit = {
    .name = "full adder: a+b+cin",
    PINS(Pins),
    SIGNALS(Signals),
    LAYERS(Layers),
};
