;TTL FPGA Logic Emulator Core
;****************************************************************
;Packed parallel gate evaluation and bit-routing routines
;for a Cortex-M0+ based digital logic emulator.
;Called from C (main.c). Reset, vector table and stack now come
;from the Keil device startup (startup_MKL05Z4.s, system_MKL05Z4.c).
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
;Program
            AREA    MyCode,CODE,READONLY
            EXPORT  SolveLayer2
            EXPORT  RouteLayer1
            EXPORT  EvalLayers

;Layer struct offsets (must match circuits.h; main.c checks them)
LAYER_OP_AND    EQU  0
LAYER_OP_OR     EQU  4
LAYER_OP_XOR    EQU  8
LAYER_OP_NOR    EQU  12
LAYER_OP_NAND   EQU  16
LAYER_OP_ADD    EQU  20
LAYER_OP_ROM    EQU  24
LAYER_ROUTEA    EQU  28
LAYER_ROUTEA_N  EQU  32
LAYER_ROUTEB    EQU  36
LAYER_ROUTEB_N  EQU  40
LAYER_TIEMASKA  EQU  44
LAYER_TIEVALA   EQU  48
LAYER_TIEMASKB  EQU  52
LAYER_TIEVALB   EQU  56
LAYER_IFMASK    EQU  60
LAYER_IFINV     EQU  64
LAYER_ROM       EQU  68
LAYER_SIZE      EQU  72

;RouteGroup struct offsets
ROUTE_MASK      EQU  0          ;uint32_t mask   DESTINATION lanes
ROUTE_ROT       EQU  4          ;uint16_t rot    rotate right 0..31
ROUTE_OFFSET    EQU  6          ;int16_t  offset source word, in bytes
ROUTE_SIZE      EQU  8          ;         from this slice's output

;Rom struct offsets
ROM_TABLE       EQU  0          ;const uint32_t *table
ROM_ADDR        EQU  4          ;const RouteGroup *addr
ROM_ADDR_N      EQU  8          ;uint32_t addrCount
ROM_ADDRMASK    EQU  12         ;uint32_t addrMask (table size - 1)

;****************************************************************
; EvalLayers
; Evaluates a whole circuit in one call.
;
; History buffer: every layer's output is KEPT, one vector after
; another, so a route can read ANY earlier layer (no pass-through
; buffers needed):
;   hist = [ word0 vector | layer 0 out | layer 1 out | ... ]
;   each vector = W words (W = words per layer)
; The layers are one flat run of slices (W per layer); slice k
; writes hist[W + k]. Nothing else changes between layers, so the
; loop has no layer or word counters at all:
;
;   out = &hist[W]
;   for each slice:
;       if ifMask and TST out[-W],ifMask fails: *out = out[-W]
;       else
;           A = tie(route(out, routeA)); B = tie(route(out, routeB))
;           *out = AND/OR/XOR/NOR/NAND/ADD/ROM lanes
;       out++
;   return out - W            (the last vector)
;
; Each RouteGroup holds its source as a byte offset from out (the
; macros in circuits.h work it out), so word and layer cost nothing
; at run time.
;
; C prototype:
;   uint32_t *EvalLayers(const Layer *layers, uint32_t layerCount,
;                        uint32_t words, uint32_t *hist);
; Input:  R0 = first Layer (layerCount * words slices)
;         R1 = number of layers
;         R2 = words per layer (W)
;         R3 = hist: (layerCount + 1) * W words, first W filled in
; Output: R0 = pointer to the last vector in hist
; Registers:
;   R4  = current slice           R8  = end of slices
;   R5  = result word             R9  = W * 4 (bytes per vector)
;   R6  = A, then Rom pointer     R11 = out (this slice's word)
;   R7, R12 = used by RouteWord
;****************************************************************
EvalLayers  PROC    {}
            PUSH    {R4-R7,LR}
            MOV     R4,R8               ;save R8, R9, R11 (callee-saved,
            MOV     R5,R9               ;PUSH can't take high regs)
            MOV     R6,R11
            PUSH    {R4-R6}

            MOVS    R4,R0               ;R4 = first slice
            MULS    R1,R2,R1            ;R1 = slices = layers * W
            MOVS    R0,#LAYER_SIZE
            MULS    R1,R0,R1            ;R1 = slices * LAYER_SIZE
            ADDS    R1,R1,R4
            MOV     R8,R1               ;R8 = end of slices
            LSLS    R2,R2,#2
            MOV     R9,R2               ;R9 = W * 4
            ADDS    R3,R3,R2
            MOV     R11,R3              ;R11 = out = &hist[W]

EL_Slice    CMP     R4,R8
            BHS     EL_Done

            ;---- if-mask: conditional slice (tests its own word) ----
            LDR     R0,[R4,#LAYER_IFMASK]
            CMP     R0,#0
            BEQ     EL_Run              ;mask 0: always run
            MOV     R1,R11
            MOV     R2,R9
            SUBS    R1,R1,R2
            LDR     R5,[R1,#0]          ;R5 = same word, previous layer
            LDR     R1,[R4,#LAYER_IFINV]
            TST     R5,R0               ;Z = 0 <=> tested bit is 1
            BEQ     EL_BitClear
            CMP     R1,#0               ;bit is 1
            BEQ     EL_Run              ;  normal: run
            B       EL_Store            ;  inverted: skip (word passes)
EL_BitClear CMP     R1,#0               ;bit is 0
            BNE     EL_Run              ;  inverted: run
            B       EL_Store            ;  normal: skip (word passes)
EL_Run

            ;---- A = tie(route(hist, routeA)) ----
            MOV     R0,R11
            LDR     R1,[R4,#LAYER_ROUTEA]
            LDR     R2,[R4,#LAYER_ROUTEA_N]
            BL      RouteWord           ;R3 = routed A
            LDR     R0,[R4,#LAYER_TIEMASKA]
            BICS    R3,R3,R0            ;clear tied lanes
            LDR     R1,[R4,#LAYER_TIEVALA]
            ANDS    R1,R1,R0
            ORRS    R3,R3,R1            ;insert constants
            MOVS    R6,R3               ;R6 = A

            ;---- B = tie(route(hist, routeB)) ----
            MOV     R0,R11
            LDR     R1,[R4,#LAYER_ROUTEB]
            LDR     R2,[R4,#LAYER_ROUTEB_N]
            BL      RouteWord           ;R3 = routed B
            LDR     R0,[R4,#LAYER_TIEMASKB]
            BICS    R3,R3,R0
            LDR     R1,[R4,#LAYER_TIEVALB]
            ANDS    R1,R1,R0
            ORRS    R3,R3,R1            ;R3 = B

            ;---- solve: R5 = OR of each op on its own lanes ----
            MOVS    R5,#0
            LDR     R0,[R4,#LAYER_OP_AND]
            CMP     R0,#0               ;no AND lanes -> skip
            BEQ     EL_Or
            MOVS    R1,R6
            ANDS    R1,R1,R3            ;A AND B
            ANDS    R1,R1,R0
            ORRS    R5,R5,R1
EL_Or       LDR     R0,[R4,#LAYER_OP_OR]
            CMP     R0,#0
            BEQ     EL_Xor
            MOVS    R1,R6
            ORRS    R1,R1,R3            ;A OR B
            ANDS    R1,R1,R0
            ORRS    R5,R5,R1
EL_Xor      LDR     R0,[R4,#LAYER_OP_XOR]
            CMP     R0,#0
            BEQ     EL_Nor
            MOVS    R1,R6
            EORS    R1,R1,R3            ;A XOR B
            ANDS    R1,R1,R0
            ORRS    R5,R5,R1
EL_Nor      LDR     R0,[R4,#LAYER_OP_NOR]
            CMP     R0,#0
            BEQ     EL_Nand
            MOVS    R1,R6
            ORRS    R1,R1,R3
            MVNS    R1,R1               ;NOT (A OR B)
            ANDS    R1,R1,R0
            ORRS    R5,R5,R1
EL_Nand     LDR     R0,[R4,#LAYER_OP_NAND]
            CMP     R0,#0
            BEQ     EL_Add
            MOVS    R1,R6
            ANDS    R1,R1,R3
            MVNS    R1,R1               ;NOT (A AND B)
            ANDS    R1,R1,R0
            ORRS    R5,R5,R1

            ;---- ADD: every adder field with ONE ADDS ----
            ;R0 = m (ADD lanes). Operand lanes: in = m AND (m >> 1),
            ;i.e. every ADD lane except the top of each field. The top
            ;lane's inputs are 0, so it can only receive the carry
            ;out: carries never leak into the next field.
EL_Add      LDR     R0,[R4,#LAYER_OP_ADD]
            CMP     R0,#0
            BEQ     EL_Rom
            LSRS    R1,R0,#1
            ANDS    R1,R1,R0            ;R1 = in (operand lanes)
            MOVS    R2,R6
            ANDS    R2,R2,R1            ;A AND in
            ANDS    R1,R1,R3            ;B AND in
            ADDS    R2,R2,R1            ;the actual addition
            ANDS    R2,R2,R0            ;keep the ADD lanes
            ORRS    R5,R5,R2

            ;---- ROM: out |= table[route(addr) & addrMask] & romLanes ----
EL_Rom      LDR     R0,[R4,#LAYER_OP_ROM]
            CMP     R0,#0
            BEQ     EL_Store
            LDR     R6,[R4,#LAYER_ROM]  ;R6 = Rom (A not needed now)
            MOV     R0,R11
            LDR     R1,[R6,#ROM_ADDR]
            LDR     R2,[R6,#ROM_ADDR_N]
            BL      RouteWord           ;R3 = address word
            LDR     R0,[R6,#ROM_ADDRMASK]
            ANDS    R3,R3,R0            ;address
            LSLS    R3,R3,#2            ;* 4 bytes
            LDR     R0,[R6,#ROM_TABLE]
            LDR     R3,[R0,R3]          ;table[address]
            LDR     R0,[R4,#LAYER_OP_ROM]
            ANDS    R3,R3,R0            ;only the ROM lanes
            ORRS    R5,R5,R3

            ;---- store, next slice ----
EL_Store    MOV     R0,R11
            STR     R5,[R0,#0]          ;*out = result
            ADDS    R0,R0,#4
            MOV     R11,R0              ;out++
            ADDS    R4,R4,#LAYER_SIZE   ;next slice
            B       EL_Slice

EL_Done     MOV     R0,R11
            MOV     R1,R9
            SUBS    R0,R0,R1            ;R0 = out - W = last vector
            POP     {R4-R6}
            MOV     R8,R4               ;restore R8, R9, R11
            MOV     R9,R5
            MOV     R11,R6
            POP     {R4-R7,PC}
            ENDP

;****************************************************************
; RouteWord (local helper for EvalLayers, no stack use)
;   R3 = OR over groups of (source ROR rot) AND mask
;   source = word at (out + offset): any word of any earlier layer
;   rot    = (src lane - dst lane) mod 32. A rotate moves bits both
;            ways, so no sign test or branch: rotate right 31 is
;            the same as shift left 1 for the lanes the mask keeps.
;   mask   = DESTINATION lanes, so wrapped-around bits are dropped.
; Input:  R0 = out (this slice's output address)
;         R1 = pointer to RouteGroup array
;         R2 = number of groups (0 allowed, pointer then unused)
; Output: R3 = routed word
; Uses:   R1, R2, R7, R12
;****************************************************************
RouteWord   PROC    {}
            MOVS    R3,#0
            LSLS    R2,R2,#3            ;count * ROUTE_SIZE
            ADDS    R2,R2,R1
            MOV     R12,R2              ;R12 = end of groups
RW_Loop     CMP     R1,R12
            BHS     RW_Done
            LDR     R2,[R1,#ROUTE_ROT]  ;R2 = rot | offset << 16
            ASRS    R7,R2,#16           ;R7 = offset (signed bytes)
            LDR     R7,[R0,R7]          ;R7 = source word
            RORS    R7,R7,R2            ;RORS uses R2 bits 7-0 = rot
            LDR     R2,[R1,#ROUTE_MASK]
            ANDS    R7,R7,R2            ;keep destination lanes
            ORRS    R3,R3,R7
            ADDS    R1,R1,#ROUTE_SIZE
            B       RW_Loop
RW_Done     BX      LR
            ENDP


;****************************************************************
; ROUTING
;****************************************************************
; RouteLayer1   LEGACY: not used by EvalLayers. It takes the OLD
;               route format {uint32 mask, int32 shift}, not the
;               RouteGroup in circuits.h. Kept for reference.
;
; R0 = source word
; R1 = destination accumulator
; R2 = pointer to route table
; R3 = number of route groups
;
; Route entry:
;   +0 : source mask
;   +4 : signed shift
;
; Positive shift -> left
; Negative shift -> right
;****************************************************************

;>>>>> SOLVE AND ACCUMULATE <<<<<


RouteLayer1 PROC {}
        PUSH    {R4-R7,LR}

RouteLoop
        CMP     R3,#0
        BEQ     RouteDone

        LDR     R4,[R2,#0]      ; mask
        LDR     R5,[R2,#4]      ; signed shift

        MOVS    R6,R0
        ANDS    R6,R4

        CMP     R5,#0
        BEQ     Merge

        BMI     ShiftRight

ShiftLeft
        LSLS    R6,R5
        B       Merge

ShiftRight
        RSBS    R5,R5,#0        ; R5 = -R5
        LSRS    R6,R5

Merge
        ORRS    R1,R6

        ADDS    R2,R2,#8
        SUBS    R3,R3,#1
        B       RouteLoop

RouteDone
        MOVS    R0,R1
        POP     {R4-R7,PC}
        ENDP


;****************************************************************
; LAYER EVALUATOR
;****************************************************************
; SolveLayer2
;
; Packed parallel gate evaluation.
;
; R0 = pointer to operation masks
; R1 = packed A inputs
; R2 = packed B inputs
;
; Output:
; R0 = packed layer result
;
; Operation mask order:
;   AND
;   OR
;   XOR
;   NOR
;   NAND
;****************************************************************

;>>>>> ENUM AND OPERATION <<<<<

; R0 -> enum (saved for later)
; R1 -> A
; R2 -> B
; R3 -> OUT
; R4 -> used for branching to operations

SolveLayer2	PROC  {}
			PUSH	{R3-R7,LR}
			MOVS 	R4,#0
			
; ---------- AND ----------
CaseAND2
        LDR     R5,[R0,#0]
        ADDS    R0,R0,#4
        CMP     R5,#0
        BEQ     CaseOR2

        MOVS    R3,R2
        ANDS    R3,R1
        ANDS    R3,R5
        ORRS    R4,R3


; ---------- OR ----------
CaseOR2
        LDR     R5,[R0,#0]
        ADDS    R0,R0,#4
        CMP     R5,#0
        BEQ     CaseXOR2

        MOVS    R3,R2
        ORRS    R3,R1
        ANDS    R3,R5
        ORRS    R4,R3


; ---------- XOR ----------
CaseXOR2
        LDR     R5,[R0,#0]
        ADDS    R0,R0,#4
        CMP     R5,#0
        BEQ     CaseNOR2

        MOVS    R3,R2
        EORS    R3,R1
        ANDS    R3,R5
        ORRS    R4,R3


; ---------- NOR ----------
CaseNOR2
        LDR     R5,[R0,#0]
        ADDS    R0,R0,#4
        CMP     R5,#0
        BEQ     CaseNAND2

        MOVS    R3,R2
        ORRS    R3,R1
        MVNS    R3,R3
        ANDS    R3,R5
        ORRS    R4,R3


; ---------- NAND ----------
CaseNAND2
        LDR     R5,[R0,#0]
        CMP     R5,#0
        BEQ     CaseEND

        MOVS    R3,R2
        ANDS    R3,R1
        MVNS    R3,R3
        ANDS    R3,R5
        ORRS    R4,R3

CaseEND
			MOVS	R0,R4	
			POP     {R3-R7,PC}
            ENDP


            ALIGN
;****************************************************************
            END
