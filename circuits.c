/*********************************************************************
 * circuits.c  --  the list of circuits.
 * Each circuit is in its own circ_*.c file (format: circuits.h,
 * template: circ_template.c). To add one: write circ_xxx.c, add it to
 * the Keil project, declare it in circuits.h, and add it here.
 *********************************************************************/
#include "circuits.h"

/* Console 'c' cycles through these; the first one runs at reset. */
const Circuit *const CircuitList[] = {
    &DemoCircuit,
    &FullAdderCircuit,
    &CounterCircuit,
    &Shift4Circuit,
    &Adder4Circuit,
    &Counter8Circuit,
    &WideCounterCircuit,
};
const uint32_t CircuitCount = COUNT_OF(CircuitList);
