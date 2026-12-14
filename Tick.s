            TTL FPGA Emulator GPIO + PIT Tick Shell
;****************************************************************
;GPIO + PIT shell around an emulated circuit.
;
;Every PIT channel 0 interrupt is one clock tick:
;  1. drive OutputWord (computed by main on the previous tick)
;     onto the OUT pins
;  2. sample every IN pin into InputWord
;  3. set TickFlag (count an overrun if main has not consumed
;     the previous tick yet)
;  4. clear the PIT interrupt flag (write 1 to clear)
;
;Subroutines (C callable, AAPCS):
;  void     GPIO_Init(const GpioPin *pins, uint32_t count)
;  uint32_t GPIO_ReadInputs(void)
;  void     GPIO_WriteOutputs(uint32_t outputWord)
;  PIT_ISR / PIT_IRQHandler (replaces the WEAK one in
;  startup_MKL05Z4.s; same style as your Lab 12 PIT_ISR)
;PIT setup itself is your Lab 12 Init_PIT_IRQ (LabIO.s, 0.01 s).
;
;Name: Shaurya Gupta
;Class: CMPE-250
;****************************************************************
            THUMB
            GBLL  MIXED_ASM_C
MIXED_ASM_C SETL  {TRUE}
            OPT   64
;****************************************************************
;Include files
            GET  MKL05Z4.s
            OPT  1
;****************************************************************
;EQUates

;GpioPin struct offsets (must match circuits.h)
GPIOPIN_LANE    EQU  0
GPIOPIN_PORT    EQU  4
GPIOPIN_PIN     EQU  8
GPIOPIN_FLAGS   EQU  12
GPIOPIN_SIZE    EQU  16

;Port selector values (must match circuits.h)
PORT_A          EQU  0
PORT_B          EQU  1

;Pin flag bits (must match circuits.h)
GPIO_OUT        EQU  (1 << 0)
GPIO_ACTIVE_LOW EQU  (1 << 1)
GPIO_PULLUP     EQU  (1 << 2)
GPIO_ACTIVE_LOW_SHIFT EQU 1

;PORTx_PCRn value for a GPIO pin
;  ISF=1 (write 1 to clear any old interrupt flag), MUX=001 (GPIO)
PCR_GPIO        EQU  (PORT_PCR_ISF_MASK :OR: PORT_PCR_MUX_SELECT_1_MASK)
;  PE=1, PS=1: internal pull-up
PCR_PULLUP      EQU  (PORT_PCR_PE_MASK :OR: PORT_PCR_PS_MASK)

;Busy pin: high while main() evaluates the circuit (scope probe).
;PTB6. Change these three if that pin is in use on your board.
BUSY_PORT_PCR   EQU  (PORTB_BASE + 4*6)     ;PORTB_PCR6
BUSY_FGPIO      EQU  FGPIOB_BASE
BUSY_MASK       EQU  (1 << 6)

;****************************************************************
;Program
            AREA    MyCode,CODE,READONLY
            EXPORT  GPIO_Init
            EXPORT  GPIO_ReadInputs
            EXPORT  GPIO_WriteOutputs
            EXPORT  PIT_IRQHandler
            EXPORT  PIT_ISR
            EXPORT  Timing_Init
            EXPORT  Timer_Now
            EXPORT  Busy_On
            EXPORT  Busy_Off

;----------------------------------------------------------------
;GPIO_Init
;Configures every pin in a GpioPin table and remembers the table
;for the ISR.
;  For each pin: PORTx_PCRn = GPIO mux (+ pull-up if GPIO_PULLUP)
;  IN : PDDR bit cleared
;  OUT: pin first driven to its inactive level, then PDDR bit set
;       (so an active-low LED does not flash on at start-up)
;Input:  R0 = pointer to GpioPin table
;        R1 = number of pins
;Uses:   R0-R3 (scratch), R4-R7 saved
;----------------------------------------------------------------
GPIO_Init   PROC    {}
            PUSH    {R4-R7,LR}
            LDR     R2,=ActivePins          ;remember table for ISR
            STR     R0,[R2,#0]
            LDR     R2,=ActivePinCount
            STR     R1,[R2,#0]
            MOVS    R4,R0                   ;R4 = current GpioPin
            MOVS    R5,R1                   ;R5 = pins left

            ;Enable PORTA and PORTB module clocks
            LDR     R0,=SIM_SCGC5
            LDR     R1,=(SIM_SCGC5_PORTA_MASK :OR: SIM_SCGC5_PORTB_MASK)
            LDR     R2,[R0,#0]
            ORRS    R2,R2,R1
            STR     R2,[R0,#0]

GI_Loop     CMP     R5,#0
            BEQ     GI_Done

            LDR     R6,[R4,#GPIOPIN_PORT]
            LSLS    R6,R6,#2                ;R6 = port index * 4
            LDR     R7,[R4,#GPIOPIN_PIN]    ;R7 = pin number
            LDR     R2,[R4,#GPIOPIN_FLAGS]  ;R2 = flags

            ;---- PORTx_PCRn: select GPIO (and pull-up) ----
            LDR     R0,=PortBaseTable
            LDR     R0,[R0,R6]              ;R0 = PORTx_BASE
            LSLS    R1,R7,#2                ;PCRn is at offset 4*n
            ADDS    R0,R0,R1                ;R0 = &PORTx_PCRn
            LDR     R1,=PCR_GPIO
            MOVS    R3,#GPIO_PULLUP
            TST     R2,R3
            BEQ     GI_NoPull
            MOVS    R3,#PCR_PULLUP
            ORRS    R1,R1,R3
GI_NoPull   STR     R1,[R0,#0]

            ;---- direction ----
            LDR     R0,=GpioBaseTable
            LDR     R0,[R0,R6]              ;R0 = GPIOx_BASE
            MOVS    R1,#1
            LSLS    R1,R1,R7                ;R1 = 1 << pin
            MOVS    R3,#GPIO_OUT
            TST     R2,R3
            BEQ     GI_Input

            ;output: drive inactive level before turning the driver on
            MOVS    R3,#GPIO_ACTIVE_LOW
            TST     R2,R3
            BEQ     GI_ActHigh
            STR     R1,[R0,#GPIO_PSOR_OFFSET]   ;active low: inactive = 1
            B       GI_SetOut
GI_ActHigh  STR     R1,[R0,#GPIO_PCOR_OFFSET]   ;active high: inactive = 0
GI_SetOut   LDR     R3,[R0,#GPIO_PDDR_OFFSET]
            ORRS    R3,R3,R1                    ;1 = output
            STR     R3,[R0,#GPIO_PDDR_OFFSET]
            B       GI_Next

GI_Input    LDR     R3,[R0,#GPIO_PDDR_OFFSET]
            BICS    R3,R3,R1                    ;0 = input
            STR     R3,[R0,#GPIO_PDDR_OFFSET]

GI_Next     ADDS    R4,R4,#GPIOPIN_SIZE
            SUBS    R5,R5,#1
            B       GI_Loop

GI_Done     POP     {R4-R7,PC}
            ENDP

;----------------------------------------------------------------
;GPIO_ReadInputs
;Builds the circuit's input word from every IN pin.
;Both ports' PDIR are read once at the start, so all inputs are
;sampled at (almost) the same instant.
;  lane bit = pin level, inverted if GPIO_ACTIVE_LOW
;Input:  none (uses ActivePins / ActivePinCount)
;Output: R0 = InputWord value
;Uses:   R1-R3 (scratch), R4-R7 saved
;----------------------------------------------------------------
GPIO_ReadInputs PROC {}
            PUSH    {R4-R7,LR}
            LDR     R1,=ActivePins
            LDR     R4,[R1,#0]              ;R4 = current GpioPin
            LDR     R1,=ActivePinCount
            LDR     R5,[R1,#0]              ;R5 = pins left
            LDR     R1,=FGPIOA_BASE
            LDR     R6,[R1,#GPIO_PDIR_OFFSET]   ;R6 = port A levels
            LDR     R1,=FGPIOB_BASE
            LDR     R7,[R1,#GPIO_PDIR_OFFSET]   ;R7 = port B levels
            MOVS    R0,#0                   ;R0 = input word

RI_Loop     CMP     R5,#0
            BEQ     RI_Done

            LDR     R3,[R4,#GPIOPIN_FLAGS]  ;R3 = flags
            MOVS    R2,#GPIO_OUT
            TST     R3,R2
            BNE     RI_Next                 ;skip OUT pins

            ;R1 = PDIR of this pin's port
            MOVS    R1,R6
            LDR     R2,[R4,#GPIOPIN_PORT]
            CMP     R2,#PORT_B
            BNE     RI_GotPort
            MOVS    R1,R7
RI_GotPort
            LDR     R2,[R4,#GPIOPIN_PIN]
            LSRS    R1,R1,R2                ;pin level -> bit 0
            MOVS    R2,#GPIO_ACTIVE_LOW
            TST     R3,R2
            BEQ     RI_NoInv
            MVNS    R1,R1                   ;active low: invert
RI_NoInv    MOVS    R2,#1
            ANDS    R1,R1,R2                ;R1 = 0 or 1
            LDR     R2,[R4,#GPIOPIN_LANE]
            LSLS    R1,R1,R2                ;move to its lane
            ORRS    R0,R0,R1

RI_Next     ADDS    R4,R4,#GPIOPIN_SIZE
            SUBS    R5,R5,#1
            B       RI_Loop

RI_Done     POP     {R4-R7,PC}
            ENDP

;----------------------------------------------------------------
;GPIO_WriteOutputs
;Drives every OUT pin from the circuit's output word.
;Each port is written with ONE store to PDOR, so all OUT pins on
;the same port change at the same instant.
;Input:  R0 = OutputWord value
;Uses:   R0-R3 (scratch), R4 saved
;----------------------------------------------------------------
GPIO_WriteOutputs PROC {}
            PUSH    {R4,LR}
            MOVS    R4,R0                   ;keep output word
            MOVS    R1,#PORT_A
            BL      WritePort
            MOVS    R0,R4
            MOVS    R1,#PORT_B
            BL      WritePort
            POP     {R4,PC}
            ENDP

;----------------------------------------------------------------
;WritePort (local helper)
;Updates the OUT pins of one port:
;  set     = pins on this port whose (possibly inverted) lane is 1
;  touched = all OUT pins on this port
;  PDOR    = (PDOR AND NOT touched) OR set      (single store)
;Input:  R0 = output word
;        R1 = port index (PORT_A or PORT_B)
;Uses:   R2-R3 (scratch), R4-R7 saved
;----------------------------------------------------------------
WritePort   PROC    {}
            PUSH    {R4-R7,LR}
            LDR     R2,=ActivePins
            LDR     R4,[R2,#0]              ;R4 = current GpioPin
            LDR     R2,=ActivePinCount
            LDR     R5,[R2,#0]              ;R5 = pins left
            MOVS    R6,#0                   ;R6 = set mask
            MOVS    R7,#0                   ;R7 = touched mask

WP_Loop     CMP     R5,#0
            BEQ     WP_Store

            LDR     R2,[R4,#GPIOPIN_PORT]
            CMP     R2,R1
            BNE     WP_Next                 ;other port
            LDR     R3,[R4,#GPIOPIN_FLAGS]
            MOVS    R2,#GPIO_OUT
            TST     R3,R2
            BEQ     WP_Next                 ;IN pin

            ;R3 = lane bit of the output word (in bit 0)
            LDR     R2,[R4,#GPIOPIN_LANE]
            MOVS    R3,R0
            LSRS    R3,R3,R2
            ;active low? shift flag bit 1 into C (no free register)
            LDR     R2,[R4,#GPIOPIN_FLAGS]
            LSRS    R2,R2,#(GPIO_ACTIVE_LOW_SHIFT + 1)
            BCC     WP_NoInv
            MVNS    R3,R3                   ;active low: invert
WP_NoInv    MOVS    R2,#1
            ANDS    R3,R3,R2                ;R3 = 0 or 1

            LDR     R2,[R4,#GPIOPIN_PIN]
            LSLS    R3,R3,R2                ;R3 = level << pin
            ORRS    R6,R6,R3                ;set mask
            MOVS    R3,#1
            LSLS    R3,R3,R2                ;R3 = 1 << pin
            ORRS    R7,R7,R3                ;touched mask

WP_Next     ADDS    R4,R4,#GPIOPIN_SIZE
            SUBS    R5,R5,#1
            B       WP_Loop

WP_Store    CMP     R7,#0
            BEQ     WP_Done                 ;no OUT pins on this port
            LDR     R2,=GpioBaseTable
            LSLS    R3,R1,#2
            LDR     R2,[R2,R3]              ;R2 = GPIOx_BASE
            LDR     R3,[R2,#GPIO_PDOR_OFFSET]
            BICS    R3,R3,R7                ;clear all our OUT pins
            ORRS    R3,R3,R6                ;set the ones that are 1
            STR     R3,[R2,#GPIO_PDOR_OFFSET]

WP_Done     POP     {R4-R7,PC}
            ENDP

;----------------------------------------------------------------
;PIT_ISR: one emulator clock tick (PIT channel 0, every 0.01 s)
;Same shape as your Lab 12 PIT_ISR: save registers, do the work,
;clear TIF (write 1 to clear), restore.
;PIT_IRQHandler is a second label on the same code, because that
;is the name in the startup file's vector table (vector 38).
;  1. registered outputs: drive the OutputWord main computed
;  2. sample IN pins into InputWord
;  3. set TickFlag (count an overrun if it was still set)
;  4. clear PIT TIF
;----------------------------------------------------------------
PIT_IRQHandler
PIT_ISR     PROC    {}
            PUSH    {R0-R3,LR}

            ;1. drive last tick's result
            LDR     R0,=OutputWord
            LDR     R0,[R0,#0]
            BL      GPIO_WriteOutputs

            ;2. sample inputs for this tick
            BL      GPIO_ReadInputs
            LDR     R1,=InputWord
            STR     R0,[R1,#0]

            ;3. tick flag; if still set, main missed a tick
            LDR     R1,=TickFlag
            LDR     R2,[R1,#0]
            CMP     R2,#0
            BEQ     PIT_NoOverrun
            LDR     R3,=OverrunCount
            LDR     R2,[R3,#0]
            ADDS    R2,R2,#1
            STR     R2,[R3,#0]
PIT_NoOverrun
            MOVS    R2,#1
            STR     R2,[R1,#0]

            ;4. clear PIT channel 0 interrupt flag
            LDR     R0,=PIT_CH0_BASE
            LDR     R1,=PIT_TFLG_TIF_MASK
            STR     R1,[R0,#PIT_TFLG_OFFSET]

            POP     {R0-R3,PC}
            ENDP

;----------------------------------------------------------------
;Timing_Init
;Sets up the two timing tools. Call after Init_PIT_IRQ (which turns
;on the PIT clock and module).
;  1. PIT channel 1: free-running stopwatch. Counts DOWN from
;     0xFFFFFFFF at the bus clock (24 MHz), no interrupt, never
;     stops. Time between two reads = first - second.
;  2. Busy pin (BUSY_*): GPIO output, starts low.
;Input:  none
;Uses:   R0-R2 (scratch)
;----------------------------------------------------------------
Timing_Init PROC    {}
            ;1. PIT channel 1 stopwatch
            LDR     R0,=PIT_CH1_BASE
            MOVS    R1,#0
            STR     R1,[R0,#PIT_TCTRL_OFFSET]   ;stop it while loading
            SUBS    R1,R1,#1                    ;R1 = 0xFFFFFFFF
            STR     R1,[R0,#PIT_LDVAL_OFFSET]
            LDR     R1,=PIT_TCTRL_TEN_MASK      ;TEN only: no interrupt
            STR     R1,[R0,#PIT_TCTRL_OFFSET]

            ;2. busy pin: PORTB clock, GPIO mux, low, output
            LDR     R0,=SIM_SCGC5
            LDR     R1,=SIM_SCGC5_PORTB_MASK
            LDR     R2,[R0,#0]
            ORRS    R2,R2,R1
            STR     R2,[R0,#0]
            LDR     R0,=BUSY_PORT_PCR
            LDR     R1,=PCR_GPIO
            STR     R1,[R0,#0]
            LDR     R0,=BUSY_FGPIO
            LDR     R1,=BUSY_MASK
            STR     R1,[R0,#GPIO_PCOR_OFFSET]   ;low first
            LDR     R2,[R0,#GPIO_PDDR_OFFSET]
            ORRS    R2,R2,R1
            STR     R2,[R0,#GPIO_PDDR_OFFSET]   ;then output
            BX      LR
            ENDP

;----------------------------------------------------------------
;Timer_Now: R0 = PIT channel 1 count (counts down, 24 MHz)
;----------------------------------------------------------------
Timer_Now   PROC    {}
            LDR     R0,=PIT_CH1_BASE
            LDR     R0,[R0,#PIT_CVAL_OFFSET]
            BX      LR
            ENDP

;----------------------------------------------------------------
;Busy_On / Busy_Off: busy pin high / low (one store each, PSOR/PCOR,
;so they can't disturb the other PORTB pins the ISR drives)
;----------------------------------------------------------------
Busy_On     PROC    {}
            LDR     R0,=BUSY_FGPIO
            LDR     R1,=BUSY_MASK
            STR     R1,[R0,#GPIO_PSOR_OFFSET]
            BX      LR
            ENDP

Busy_Off    PROC    {}
            LDR     R0,=BUSY_FGPIO
            LDR     R1,=BUSY_MASK
            STR     R1,[R0,#GPIO_PCOR_OFFSET]
            BX      LR
            ENDP

            ALIGN
;****************************************************************
;Constants
            AREA    MyConst,DATA,READONLY
;Index with (port index * 4)
;FGPIO = fast single-cycle alias of GPIO (same as your Init_LED)
GpioBaseTable
            DCD     FGPIOA_BASE
            DCD     FGPIOB_BASE
PortBaseTable
            DCD     PORTA_BASE
            DCD     PORTB_BASE
;****************************************************************
;Variables
            AREA    MyData,DATA,READWRITE
            EXPORT  TickFlag
            EXPORT  InputWord
            EXPORT  OutputWord
            EXPORT  OverrunCount
TickFlag        SPACE   4       ;1 = tick happened, main clears it
InputWord       SPACE   4       ;IN pins sampled this tick
OutputWord      SPACE   4       ;OUT pins to drive next tick
OverrunCount    SPACE   4       ;ticks main() was too slow for
ActivePins      SPACE   4       ;pointer to GpioPin table
ActivePinCount  SPACE   4       ;number of GpioPin entries
;****************************************************************
            END
