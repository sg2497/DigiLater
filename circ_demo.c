/*********************************************************************
 * circ_demo.c  --  DemoCircuit: 1 layer, combinational
 *
 *   in0 --+--[AND]--> red    (carry)
 *   in1 --+--[XOR]--> green  (sum)
 *         +--[OR ]--> blue
 *
 *   lanes     0        1        2
 *   word0     in0      in1      -
 *   layer 0   AND      XOR      OR        <- OutputWord
 *
 *   Console: i 3 -> OUT = 0x5 (red + blue)
 *********************************************************************/
#include "circuits.h"

static const GpioPin Pins[] = {
    PIN_IN (0, A,  5, GPIO_PULLUP | GPIO_ACTIVE_LOW),   /* in0   */
    PIN_IN (1, A,  6, GPIO_PULLUP | GPIO_ACTIVE_LOW),   /* in1   */
    PIN_OUT(0, B,  8, GPIO_ACTIVE_LOW),                 /* red   */
    PIN_OUT(1, B,  9, GPIO_ACTIVE_LOW),                 /* green */
    PIN_OUT(2, B, 10, GPIO_ACTIVE_LOW),                 /* blue  */
};

/* every gate: A = in0, B = in1 */
static const RouteGroup L0A[] = { WIRE(0, 0), WIRE(0, 1), WIRE(0, 2) };
static const RouteGroup L0B[] = { WIRE(1, 0), WIRE(1, 1), WIRE(1, 2) };

static const Layer Layers[] = {
    {   /* layer 0 */
        .opMasks = { [OP_AND] = LANE(0), [OP_XOR] = LANE(1), [OP_OR] = LANE(2) },
        ROUTE_A(L0A),
        ROUTE_B(L0B),
    },
};

static const Signal Signals[] = {
    IN_SIG("in0", 0, 1), IN_SIG("in1", 1, 1),
    OUT_SIG("and", 0, 1), OUT_SIG("xor", 1, 1), OUT_SIG("or", 2, 1),
};

const Circuit DemoCircuit = {
    .name = "demo: AND/XOR/OR",
    PINS(Pins),
    SIGNALS(Signals),
    LAYERS(Layers),
};
