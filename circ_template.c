/*********************************************************************
 * circ_template.c  --  blank circuit. NOT in the build.
 *
 * To make a new circuit:
 *   1. Copy this file to circ_<name>.c and rename TemplateCircuit.
 *   2. Fill in the lane table, pins, routes and layers below.
 *   3. Add the file to the Keil project (Source Group 1).
 *   4. Declare it in circuits.h:  extern const Circuit <Name>Circuit;
 *   5. Add &<Name>Circuit to CircuitList in circuits.c.
 *
 * Plan the lanes first, as a table (one row per word):
 *
 *   lanes     0        1        2        3
 *   word0     ...      ...      ...      ...     <- inputs (+ Q lanes)
 *   layer 0   ...      ...      ...      ...
 *   layer N   ...      ...      ...      ...     <- OutputWord (+ next Q)
 *
 * Rules:
 *   - Each layer reads ONLY the word before it (word0 for layer 0).
 *   - A signal that must survive a layer needs a buffer: x AND x.
 *   - Every lane you use needs exactly one op bit, else it outputs 0.
 *   - Flip-flops: put their lanes in stateMask. In word0 those lanes are
 *     Q (current state); in the last layer they are D (next state).
 *     Input pins must not use state lanes.
 *   - Layers with an ifMask keep the old word when skipped, so their
 *     lanes should keep their own position (WIRE(n, n)).
 *   - More than 32 lanes: set WIDE_LAYERS(Layers, words) and write
 *     each layer as `words` slices (word 0, word 1, ...). Lane n is
 *     word n/32; routes go in the slice of their destination word.
 *     Pins only reach lanes 0-31. See circ_wide_counter.c.
 *
 * Helpers (circuits.h):
 *   LANE(n), LANES(lo, hi)           lane masks
 *   WIRE(src, dst), BUS(src, dst, w) RouteGroup entries
 *   PIN_IN / PIN_OUT(lane, A|B, pin, flags)
 *   ROUTE_A(arr), ROUTE_B(arr), PINS(arr), LAYERS(arr), WIDE_LAYERS(arr, w)
 *   IN_SIG / OUT_SIG("name", lane, width), SIGNALS(arr)
 *********************************************************************/
#include "circuits.h"

static const GpioPin Pins[] = {
    PIN_IN (0, A, 5, GPIO_PULLUP | GPIO_ACTIVE_LOW),    /* input  lane 0  */
    PIN_OUT(0, B, 8, GPIO_ACTIVE_LOW),                  /* output lane 0  */
};

/* layer 0 wiring: what lands on input A / input B of each lane */
static const RouteGroup L0A[] = { WIRE(0, 0) };
static const RouteGroup L0B[] = { WIRE(0, 0) };

static const Layer Layers[] = {
    {   /* layer 0 */
        .opMasks  = { [OP_AND] = LANE(0) },  /* also OP_OR, OP_XOR, OP_NOR, OP_NAND */
        ROUTE_A(L0A),
        ROUTE_B(L0B),
        /* optional:
        .tieMaskA = LANE(1), .tieValA = LANE(1),    constant 1 on A of lane 1
        .ifMask   = LANE(7), .ifInvert = 0,         run only when bit 7 = 1
        */
    },
};

/* names for the console (optional): IN from InputWord, OUT from OutputWord */
static const Signal Signals[] = {
    IN_SIG("in", 0, 1),
    OUT_SIG("out", 0, 1),
};

const Circuit TemplateCircuit = {
    .name          = "template",
    PINS(Pins),
    SIGNALS(Signals),
    LAYERS(Layers),
    /* flip-flops (leave out for a combinational circuit):
    .stateMask     = { LANES(0, 3) },
    .stateReset    = { 0 },
    .clockDiv      = 50,          50 ticks = 0.5 s per clock
    .clockEnMask   = LANE(4),     clock runs while lane 4 = 1
    .clockEnInvert = 0,
    */
};
