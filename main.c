/*********************************************************************
 * main.c
 * KL05 FPGA logic emulator: GPIO + PIT tick shell with a UART console.
 *
 * Each PIT interrupt (PIT_ISR in Tick.s, every 0.01 s) drives the
 * previous outputs, samples the IN pins and sets TickFlag. main()
 * waits for TickFlag, evaluates the circuit once, and leaves the
 * result in OutputWord for the next tick.
 *
 * UART console (9600 8N1, your Lab 12 Init_UART0_IRQ), single keys:
 *   s  status: input word, output word, overrun count
 *   i  set inputs from the terminal (hex + Enter); pins are ignored
 *   g  go back to reading inputs from the GPIO pins
 *   p  pause / resume the simulation
 *   n  next: while paused, run exactly one tick and print it
 *   e  edge: while paused, run ticks up to and including the next clock edge
 *   w  watch on/off: print IN/OUT whenever the output changes
 *   l  layers: print every layer's output for the current inputs + state
 *   c  next circuit in CircuitList (circuits.c)
 *   r  reset the flip-flops (Q = stateReset)
 *   k  set the clock period in ticks (hex + Enter)
 *   t  timing: how long one evaluation takes (last / max), then clear max
 *   m  unit-delay mode on/off: each step moves signals ONE layer, so you
 *      see the ripple (and glitches) instead of only the settled result
 *   d  ticks per layer step in unit-delay mode (hex + Enter, default 1)
 *
 * Scope pins: PTB6 (busy, Tick.s) is high while main() evaluates the
 * circuit. Clocked circuits put the clock on lane 31 (CLOCK_LANE), so a
 * PIN_OUT(CLOCK_LANE, ...) shows it next to Q.
 *
 * Tick vs clock: a tick is one PIT interrupt (0.01 s) = one evaluation of
 * the combinational layers. The clock is slower: every clockDiv ticks a
 * clock edge loads the flip-flops (Q) from the last layer's state lanes.
 *   ?  help
 *********************************************************************/
#include <stdint.h>
#include "circuits.h"

#define MAX_STRING 79

/*---------------- Emulator core (EmulatorCore.s) ----------------*/
extern uint32_t SolveLayer2(const uint32_t *masks, uint32_t A, uint32_t B);
extern uint32_t RouteLayer1(uint32_t source, uint32_t destination,
                            const RouteGroup *routes, uint32_t count);
/* Whole circuit in one call: every layer, every word (route -> tie ->
   solve per slice). vec holds 2 * words words: fill vec[0..words-1]
   with the word0 vector; returns a pointer to the result vector. */
extern uint32_t *EvalLayers(const Layer *layers, uint32_t layerCount,
                            uint32_t words, uint32_t *vec);

/* Compile-time checks: EmulatorCore.s uses fixed offsets (LAYER_* EQUs).
   If one of these fails to compile, fix the EQUs to match circuits.h. */
#include <stddef.h>
#define STATIC_CHECK(name, cond) typedef char name[(cond) ? 1 : -1]
STATIC_CHECK(check_layer_size,   sizeof(Layer) == 64);
STATIC_CHECK(check_layer_add,    offsetof(Layer, opMasks[OP_ADD]) == 20);
STATIC_CHECK(check_layer_ifMask, offsetof(Layer, ifMask) == 56);
STATIC_CHECK(check_layer_routeA, offsetof(Layer, routeA) == 24);
STATIC_CHECK(check_layer_routeB, offsetof(Layer, routeB) == 32);
STATIC_CHECK(check_layer_tieA,   offsetof(Layer, tieMaskA) == 40);
STATIC_CHECK(check_layer_tieB,   offsetof(Layer, tieMaskB) == 48);
STATIC_CHECK(check_route_size,   sizeof(RouteGroup) == 8);
STATIC_CHECK(check_route_shift,  offsetof(RouteGroup, shift) == 4);
STATIC_CHECK(check_route_word,   offsetof(RouteGroup, srcWord) == 6);

/*---------------- Shell (Tick.s) ----------------*/
extern void GPIO_Init(const GpioPin *pins, uint32_t count);
extern void GPIO_WriteOutputs(uint32_t outputWord);

/* Shared with PIT_ISR: volatile so the compiler re-reads them */
extern volatile uint32_t TickFlag;      /* set by ISR each tick         */
extern volatile uint32_t InputWord;     /* sampled IN pins              */
extern volatile uint32_t OutputWord;    /* driven to OUT pins next tick */
extern volatile uint32_t OverrunCount;  /* ticks missed by main()       */

/* Timing (Tick.s): PIT channel 1 stopwatch + busy pin */
extern void     Timing_Init(void);
extern uint32_t Timer_Now(void);        /* counts DOWN at 24 MHz      */
extern void     Busy_On(void);
extern void     Busy_Off(void);
#define BUS_MHZ         24u             /* PIT clock = bus clock      */
#define TICK_BUS_CYCLES 239862u         /* PIT_LDVAL_10ms + 1 (LabIO.s) */

/*---------------- Your Lab 10/12 routines (LabIO.s) ----------------*/
extern void     Init_UART0_IRQ(void);
extern void     Init_PIT_IRQ(void);
extern void     PutChar(char Character);
extern char     GetChar(void);
extern uint32_t CharCount(void);
extern void     GetStringSB(char String[], int StringBufferCapacity);
extern void     PutStringSB(char String[], int StringBufferCapacity);
extern void     PutNumHex(uint32_t);
extern void     PutNumUB(uint32_t);

/*---------------- Console helpers ----------------*/
static void PutText(const char *text)
{
    PutStringSB((char *)text, MAX_STRING + 1);
}

static void NewLine(void)
{
    PutChar('\r');
    PutChar('\n');
}

/* value of a named signal: width lanes starting at lane */
static uint32_t SignalValue(const Signal *s, uint32_t word)
{
    uint32_t mask = (s->width >= 32u) ? 0xFFFFFFFFu : ((1u << s->width) - 1u);
    return (word >> s->lane) & mask;
}

/* IN=0x.. OUT=0x..  a=1 b=0 | sum=1 cout=0   (names if the circuit has them) */
static void PrintIO(const Circuit *c, uint32_t in, uint32_t out)
{
    uint32_t i, dir;
    PutText("IN=0x");
    PutNumHex(in);
    PutText(" OUT=0x");
    PutNumHex(out);
    if (c->signalCount != 0u) {
        PutText(" ");
        for (dir = SIG_IN; dir <= SIG_OUT; dir++) {
            if (dir == SIG_OUT) PutText(" |");
            for (i = 0u; i < c->signalCount; i++) {
                const Signal *s = &c->signals[i];
                if (s->dir != dir) continue;
                PutChar(' ');
                PutText(s->name);
                PutChar('=');
                PutNumUB(SignalValue(s, dir == SIG_IN ? in : out));
            }
        }
    }
    NewLine();
}

static void PrintHelp(void)
{
    PutText("s=status i=set inputs g=GPIO inputs p=pause n=step w=watch");
    NewLine();
    PutText("l=layer outputs c=next circuit e=step to clock edge r=reset k=clock ticks");
    NewLine();
    PutText("t=timing (eval time, scope: PTB6 busy, lane 31 clock)");
    NewLine();
    PutText("m=unit-delay mode (1 layer per step) d=ticks per layer step");
    NewLine();
}

/* Parses up to 8 hex digits, optional 0x. Returns 0 if the text is bad. */
static int ParseHex(const char *text, uint32_t *value)
{
    uint32_t v = 0u;
    int digits = 0;

    if (text[0] == '0' && (text[1] == 'x' || text[1] == 'X')) {
        text += 2;
    }
    for (; *text != '\0'; text++) {
        char c = *text;
        uint32_t d;
        if (c >= '0' && c <= '9')      d = (uint32_t)(c - '0');
        else if (c >= 'a' && c <= 'f') d = (uint32_t)(c - 'a' + 10);
        else if (c >= 'A' && c <= 'F') d = (uint32_t)(c - 'A' + 10);
        else return 0;
        if (++digits > 8) return 0;
        v = (v << 4) | d;
    }
    if (digits == 0) return 0;
    *value = v;
    return 1;
}

/*---------------- Circuit ----------------*/
/* Words per layer: 0 in a circuit file means 1 */
static uint32_t Words(const Circuit *c)
{
    return (c->words != 0u && c->words <= MAX_WORDS) ? c->words : 1u;
}

/*---------------- Flip-flop state (see Tick) ----------------*/
static uint32_t Q[MAX_WORDS]; /* state: the flip-flops, one word per word */
static uint32_t clockCount;   /* ticks since the last clock edge          */
static uint32_t clockDiv;     /* ticks per clock edge (from circuit)      */
static uint32_t Vec[2 * MAX_WORDS]; /* EvalLayers buffer: cur + next      */

static int HasState(const Circuit *c)
{
    uint32_t j;
    for (j = 0u; j < Words(c); j++) {
        if (c->stateMask[j] != 0u) return 1;
    }
    return 0;
}

/* word0 vector into Vec[0..W-1]: inputs (word 0 only) + current state */
static void FirstVector(const Circuit *c, uint32_t in)
{
    uint32_t j;
    Vec[0] = (in & ~c->stateMask[0]) | (Q[0] & c->stateMask[0]);
    for (j = 1u; j < Words(c); j++) {
        Vec[j] = Q[j] & c->stateMask[j];
    }
}

/* One evaluation of all layers. Returns the result vector. */
static const uint32_t *EvalCircuit(const Circuit *c, uint32_t in)
{
    FirstVector(c, in);
    return EvalLayers(c->layers, c->layerCount, Words(c), Vec);
}

static void PrintVector(const uint32_t *v, uint32_t words)
{
    uint32_t j = words;
    while (j-- != 0u) {                 /* highest word first, like a number */
        PutNumHex(v[j]);
        if (j != 0u) PutChar(':');
    }
}

static void PrintCircuitName(const Circuit *c)
{
    PutText("circuit: ");
    PutText(c->name);
    PutText(" (");
    PutNumUB(c->layerCount);
    PutText(" layers x ");
    PutNumUB(Words(c));
    PutText(" words)");
    NewLine();
}

static void PrintState(const Circuit *c)
{
    if (!HasState(c)) {
        PutText("no flip-flops");
    } else {
        PutText("Q=0x");
        PrintVector(Q, Words(c));
        PutText(" clock=");
        PutNumUB(clockDiv);
        PutText(" ticks");
    }
    NewLine();
}

/*---------------- Flip-flops and clock ----------------*/

/* Clock enable: TST the input word with clockEnMask (0 = always on). */
static int ClockEnabled(const Circuit *c, uint32_t in)
{
    int bitSet;
    if (c->clockEnMask == 0u) {
        return 1;
    }
    bitSet = (in & c->clockEnMask) != 0u;
    return c->clockEnInvert ? !bitSet : bitSet;
}

/*---------------- Unit-delay (timing) mode ----------------
 * Normal mode: every tick runs ALL layers, so outputs are always the
 * settled result (zero-delay logic, like a functional simulation).
 * Unit-delay mode: every gate has a delay of one step. Each step, every
 * layer computes from what the layer BEFORE it held on the previous
 * step, so a change at the inputs moves one layer per step and you can
 * watch the ripple (and glitches) reach the outputs. Like a timing
 * simulation where each layer = one gate delay.
 * Stage[i] holds layer i's current output (W words each). Layers are
 * updated last to first, so each one still sees the OLD value of the
 * layer before it: all layers step at the same instant.
 * A clock edge samples whatever the last layer holds right then: if the
 * clock is faster than layers x step, the flip-flops catch signals that
 * haven't arrived yet (a setup-time violation, on purpose).
 *------------------------------------------------------------*/
#define MAX_STAGE_LAYERS 16
static int      unitDelay;              /* 1: unit-delay mode on           */
static int      stagesValid;            /* 0: settle before the next step  */
static uint32_t stepDiv = 1u;           /* ticks per layer step            */
static uint32_t stepCount;              /* ticks since the last step       */
static uint32_t Stage[MAX_STAGE_LAYERS * MAX_WORDS];

/* fill every stage with its settled value (start of unit-delay mode) */
static void SettleStages(const Circuit *c, uint32_t in)
{
    uint32_t W = Words(c), i, j;
    const uint32_t *v;
    FirstVector(c, in);
    for (i = 0u; i < c->layerCount; i++) {
        v = EvalLayers(c->layers + i * W, 1u, W, Vec);
        for (j = 0u; j < W; j++) {
            Vec[j] = v[j];
            Stage[i * W + j] = v[j];
        }
    }
}

/* one unit-delay step: every layer advances one gate delay */
static void StepStages(const Circuit *c, uint32_t in)
{
    uint32_t W = Words(c), i = c->layerCount, j;
    const uint32_t *v;
    while (i-- != 0u) {                 /* last layer first */
        if (i == 0u) {
            FirstVector(c, in);         /* layer 0 reads inputs + Q */
        } else {
            for (j = 0u; j < W; j++) Vec[j] = Stage[(i - 1u) * W + j];
        }
        v = EvalLayers(c->layers + i * W, 1u, W, Vec);
        for (j = 0u; j < W; j++) Stage[i * W + j] = v[j];
    }
}

/* the last layer's output this tick, in either mode */
static const uint32_t *Evaluate(const Circuit *c, uint32_t in)
{
    if (!unitDelay || c->layerCount == 0u) {
        return EvalCircuit(c, in);
    }
    if (!stagesValid) {
        SettleStages(c, in);
        stagesValid = 1;
        stepCount = 0u;
    } else if (++stepCount >= (stepDiv != 0u ? stepDiv : 1u)) {
        stepCount = 0u;
        StepStages(c, in);
    }
    return &Stage[(c->layerCount - 1u) * Words(c)];
}

/* One tick: evaluate the layers; on a clock edge load the flip-flops.
 * Returns the output word = word 0 (state lanes show Q).
 * *edge = 1 on a clock edge. */
static uint32_t Tick(const Circuit *c, uint32_t in, int *edge)
{
    const uint32_t *res = Evaluate(c, in);
    uint32_t out = res[0];
    uint32_t j;
    *edge = 0;
    if (HasState(c)) {
        clockCount++;
        if (clockCount >= (clockDiv != 0u ? clockDiv : 1u)) {
            clockCount = 0u;
            *edge = 1;
            if (ClockEnabled(c, in)) {
                for (j = 0u; j < Words(c); j++) {   /* all flip-flops at once */
                    Q[j] = res[j] & c->stateMask[j];
                }
            }
        }
        out = (out & ~c->stateMask[0]) | (Q[0] & c->stateMask[0]);
        /* clock waveform on CLOCK_LANE: rises with the edge (when Q
           changes), high for the first half of the period */
        out &= ~LANE(CLOCK_LANE);
        if (clockCount * 2u < (clockDiv != 0u ? clockDiv : 1u)) {
            out |= LANE(CLOCK_LANE);
        }
    }
    return out;
}

static void ResetState(const Circuit *c)
{
    uint32_t j;
    for (j = 0u; j < MAX_WORDS; j++) {
        Q[j] = (j < Words(c)) ? (c->stateReset[j] & c->stateMask[j]) : 0u;
    }
    clockCount = 0u;
    stagesValid = 0;                    /* unit-delay: settle again */
}

/* Switch the shell to another circuit: old outputs off, new pins set up. */
static void LoadCircuit(const Circuit *c)
{
    ResetState(c);
    clockDiv = c->clockDiv;
    __disable_irq();
    GPIO_WriteOutputs(0u);          /* old circuit's OUT pins -> inactive */
    OutputWord = 0u;
    GPIO_Init(c->pins, c->pinCount);
    TickFlag = 0u;
    __enable_irq();
}

int main(void)
{
    uint32_t       circuitIndex = 0u;
    const Circuit *circuit = CircuitList[0];
    static char line[MAX_STRING + 1];  /* static: keep it off the small stack */
    uint32_t uartInputs    = 0u;  /* inputs typed with 'i'            */
    int      useUartInputs = 0;   /* 1: use uartInputs, 0: use pins   */
    int      paused        = 0;   /* 1: clock stopped                 */
    uint32_t stepTicks     = 0u;  /* ticks to run while paused        */
    int      watch         = 0;   /* 1: print when output changes     */
    uint32_t evalLast      = 0u;  /* bus cycles of the last evaluation */
    uint32_t evalMax       = 0u;  /* worst case since the last 't'     */
    uint32_t lastOut       = 0u;

    ResetState(circuit);
    clockDiv = circuit->clockDiv;
    __disable_irq();                        /* CPSID I */
    GPIO_Init(circuit->pins, circuit->pinCount);
    Init_UART0_IRQ();
    Init_PIT_IRQ();
    Timing_Init();                          /* after PIT module is on */
    __enable_irq();                         /* CPSIE I */

    PutText("FPGA emulator running.");
    NewLine();
    PrintCircuitName(circuit);
    PrintHelp();

    for (;;) {
        /*---- one circuit tick ----*/
        if (TickFlag != 0u) {
            TickFlag = 0u;
            if (!paused || stepTicks != 0u) {
                int      edge;
                uint32_t in  = useUartInputs ? uartInputs : InputWord;
                uint32_t start, out;
                Busy_On();                          /* scope: PTB6 high */
                start = Timer_Now();
                out = Tick(circuit, in, &edge);
                evalLast = start - Timer_Now();     /* counts down      */
                Busy_Off();
                if (evalLast > evalMax) evalMax = evalLast;
                OutputWord = out;
                if (stepTicks != 0u) {
                    stepTicks--;
                    if (stepTicks == 0u) {          /* last step: show it */
                        if (edge) PutText("edge ");
                        PrintIO(circuit, in, out);
                    }
                } else if (watch &&
                           ((out ^ lastOut) & ~LANE(CLOCK_LANE)) != 0u) {
                    /* the clock lane alone toggling is not a change */
                    PrintIO(circuit, in, out);
                }
                lastOut = out;
            }
        }

        /*---- console: only when a key is waiting, so ticks keep running ----*/
        if (CharCount() != 0u) {
            char c = GetChar();
            switch (c) {
            case 's':
            case 'S':
                PrintCircuitName(circuit);
                PrintIO(circuit, useUartInputs ? uartInputs : InputWord, OutputWord);
                PrintState(circuit);
                PutText("overruns=0x");
                PutNumHex(OverrunCount);
                PutText(paused ? " paused" : " running");
                PutText(useUartInputs ? " inputs=UART" : " inputs=GPIO");
                if (unitDelay) {
                    PutText(" unit-delay, layer step=");
                    PutNumUB(stepDiv);
                    PutText(" ticks");
                }
                NewLine();
                break;
            case 'i':
            case 'I':
                /* Blocks while you type: ticks during typing are not
                   evaluated and show up in the overrun count. */
                PutText("inputs (hex)> ");
                GetStringSB(line, MAX_STRING + 1);
                if (ParseHex(line, &uartInputs)) {
                    useUartInputs = 1;
                    PutText("using UART inputs 0x");
                    PutNumHex(uartInputs);
                } else {
                    PutText("bad hex value");
                }
                NewLine();
                break;
            case 'g':
            case 'G':
                useUartInputs = 0;
                PutText("using GPIO inputs");
                NewLine();
                break;
            case 'p':
            case 'P':
                paused = !paused;
                PutText(paused ? "paused" : "running");
                NewLine();
                break;
            case 'n':
            case 'N':
                if (paused) {
                    stepTicks = 1u;
                } else {
                    PutText("pause first (p)");
                    NewLine();
                }
                break;
            case 'e':
            case 'E':
                if (!paused) {
                    PutText("pause first (p)");
                    NewLine();
                } else if (!HasState(circuit)) {
                    PutText("no flip-flops in this circuit");
                    NewLine();
                } else {
                    uint32_t div = clockDiv != 0u ? clockDiv : 1u;
                    stepTicks = div - clockCount;   /* up to the next edge */
                }
                break;
            case 'r':
            case 'R':
                ResetState(circuit);
                PutText("reset: ");
                PrintState(circuit);
                break;
            case 'k':
            case 'K': {
                uint32_t v;
                PutText("ticks per clock (hex)> ");
                GetStringSB(line, MAX_STRING + 1);
                if (ParseHex(line, &v) && v != 0u) {
                    clockDiv = v;
                    clockCount = 0u;
                    PrintState(circuit);
                } else {
                    PutText("bad value");
                    NewLine();
                }
                break;
            }
            case 't':
            case 'T':
                /* PIT ch1 runs at 24 MHz: us = cycles / 24.
                   CPU (48 MHz) cycles = 2 * bus cycles. */
                PutText("eval last=");
                PutNumUB(evalLast / BUS_MHZ);
                PutText("us max=");
                PutNumUB(evalMax / BUS_MHZ);
                PutText("us (");
                PutNumUB(evalMax * 2u);
                PutText(" CPU cycles) of 10000us tick = ");
                PutNumUB((evalMax * 100u + TICK_BUS_CYCLES - 1u) / TICK_BUS_CYCLES);
                PutText("%");
                NewLine();
                evalMax = 0u;
                break;
            case 'm':
            case 'M':
                if (!unitDelay && circuit->layerCount > MAX_STAGE_LAYERS) {
                    PutText("too many layers for unit-delay mode");
                    NewLine();
                    break;
                }
                unitDelay = !unitDelay;
                stagesValid = 0;            /* start from settled values */
                PutText(unitDelay ? "unit-delay mode: 1 layer per step"
                                  : "normal mode: all layers per tick");
                NewLine();
                break;
            case 'd':
            case 'D': {
                uint32_t v;
                PutText("ticks per layer step (hex)> ");
                GetStringSB(line, MAX_STRING + 1);
                if (ParseHex(line, &v) && v != 0u) {
                    stepDiv = v;
                    stepCount = 0u;
                    PutText("layer step = ");
                    PutNumUB(stepDiv);
                    PutText(" ticks");
                } else {
                    PutText("bad value");
                }
                NewLine();
                break;
            }
            case 'w':
            case 'W':
                watch = !watch;
                PutText(watch ? "watch on" : "watch off");
                NewLine();
                break;
            case 'l':
            case 'L': {
                uint32_t in = useUartInputs ? uartInputs : InputWord;
                uint32_t i;
                uint32_t W = Words(circuit);
                const uint32_t *v;
                if (unitDelay && stagesValid) {
                    /* signals in flight: what each layer holds NOW */
                    for (i = 0u; i < circuit->layerCount; i++) {
                        PutText("stage ");
                        PutNumUB(i);
                        PutText(" 0x");
                        PrintVector(&Stage[i * W], W);
                        NewLine();
                    }
                    break;
                }
                /* one layer at a time: EvalLayers with count 1, then
                   feed its result back in as the next layer's input */
                FirstVector(circuit, in);
                PutText("word0   0x");
                PrintVector(Vec, W);
                NewLine();
                for (i = 0u; i < circuit->layerCount; i++) {
                    uint32_t j;
                    v = EvalLayers(circuit->layers + i * W, 1u, W, Vec);
                    for (j = 0u; j < W; j++) Vec[j] = v[j];
                    PutText("layer ");
                    PutNumUB(i);
                    PutText(" 0x");
                    PrintVector(Vec, W);
                    NewLine();
                }
                break;
            }
            case 'c':
            case 'C':
                circuitIndex = (circuitIndex + 1u) % CircuitCount;
                circuit = CircuitList[circuitIndex];
                LoadCircuit(circuit);
                if (circuit->layerCount > MAX_STAGE_LAYERS) unitDelay = 0;
                lastOut = 0u;
                PrintCircuitName(circuit);
                break;
            default:
                PrintHelp();
                break;
            }
        }
    }
}
