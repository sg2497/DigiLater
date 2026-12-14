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
LAYER_ROUTEA    EQU  24
LAYER_ROUTEA_N  EQU  28
LAYER_ROUTEB    EQU  32
LAYER_ROUTEB_N  EQU  36
LAYER_TIEMASKA  EQU  40
LAYER_TIEVALA   EQU  44
LAYER_TIEMASKB  EQU  48
LAYER_TIEVALB   EQU  52
LAYER_IFMASK    EQU  56
LAYER_IFINV     EQU  60
LAYER_SIZE      EQU  64
LAYER_SIZE_SHIFT EQU 6          ;64 = 1 << 6

;RouteGroup struct offsets
ROUTE_MASK      EQU  0          ;uint32_t mask (bits of the source word)
ROUTE_SHIFT     EQU  4          ;int16_t  shift (+ left, - right)
ROUTE_SRCWORD   EQU  6          ;uint16_t source word index
ROUTE_SIZE      EQU  8

;Stack frame of EvalLayers (after the pushes)
EL_J            EQU  0          ;word index j inside the current layer
EL_FRAME        EQU  8          ;keep SP 8-byte aligned

;****************************************************************
; EvalLayers
; Evaluates a whole circuit (all layers, all words) in one call.
;
; Multi-word: a circuit is W words wide (W = 1..8), so lanes
; 0..32W-1. Lane n lives in word n/32, bit n%32. Each layer is W
; Layer structs in a row ("slices"): slice j computes word j of
; the layer's output from ALL words of the previous output.
; Like multi-precision math (Lab 8): one loop over the words,
; with routes carrying bits from one word into another.
;
;   cur  = vec[0..W-1]       (caller fills: word0 vector)
;   next = vec[W..2W-1]      (scratch)
;   for each layer:
;       for j = 0..W-1:                    slice = next Layer
;           if ifMask and TST cur[j],ifMask fails: next[j] = cur[j]
;           else
;               A = tie(route(cur, routeA))
;               B = tie(route(cur, routeB))
;               next[j] = AND/OR/XOR/NOR/NAND/ADD lanes of A,B
;       swap cur, next        (ping-pong: no copying)
;   return cur
;
; C prototype:
;   uint32_t *EvalLayers(const Layer *layers, uint32_t layerCount,
;                        uint32_t words, uint32_t *vec);
; Input:  R0 = first Layer (layerCount * words of them)
;         R1 = number of layers
;         R2 = words per layer (W)
;         R3 = vec: 2W words, vec[0..W-1] = input vector
; Output: R0 = pointer to the result vector (vec or vec + W)
; Registers:
;   R4  = current Layer (slice)   R8  = end of Layer array
;   R5  = result word             R9  = W
;   R6  = A                       R10 = cur vector
;   R7  = used by RouteWord       R11 = next vector
;   R12 = used by RouteWord       [SP+EL_J] = j
;****************************************************************
EvalLayers  PROC    {}
            PUSH    {R4-R7,LR}
            MOV     R4,R8               ;save R8-R11 (callee-saved,
            MOV     R5,R9               ;PUSH can't take high regs)
            MOV     R6,R10
            MOV     R7,R11
            PUSH    {R4-R7}
            SUB     SP,SP,#EL_FRAME

            MOVS    R4,R0               ;R4 = layer pointer
            MOV     R9,R2               ;R9 = W
            MULS    R1,R2,R1            ;R1 = layers * W = slices
            LSLS    R1,R1,#LAYER_SIZE_SHIFT
            ADDS    R1,R1,R4
            MOV     R8,R1               ;R8 = end of layers
            MOV     R10,R3              ;R10 = cur = vec
            LSLS    R2,R2,#2
            ADDS    R3,R3,R2
            MOV     R11,R3              ;R11 = next = vec + W

EL_Layer    CMP     R4,R8
            BHS     EL_Done
            MOVS    R0,#0
            STR     R0,[SP,#EL_J]       ;j = 0

EL_Slice    ;---- R5 = cur[j]: the result if this slice is skipped ----
            LDR     R0,[SP,#EL_J]
            LSLS    R0,R0,#2
            MOV     R1,R10
            LDR     R5,[R1,R0]

            ;---- if-mask: conditional slice (tests its own word) ----
            LDR     R0,[R4,#LAYER_IFMASK]
            TST     R0,R0
            BEQ     EL_Run              ;mask 0: always run
            LDR     R1,[R4,#LAYER_IFINV]
            TST     R5,R0               ;Z = 0 <=> tested bit is 1
            BEQ     EL_BitClear
            CMP     R1,#0               ;bit is 1
            BEQ     EL_Run              ;  normal: run
            B       EL_Store            ;  inverted: skip
EL_BitClear CMP     R1,#0               ;bit is 0
            BNE     EL_Run              ;  inverted: run
            B       EL_Store            ;  normal: skip (word unchanged)
EL_Run

            ;---- A = tie(route(cur, routeA)) ----
            MOV     R0,R10
            LDR     R1,[R4,#LAYER_ROUTEA]
            LDR     R2,[R4,#LAYER_ROUTEA_N]
            BL      RouteWord           ;R3 = routed A
            LDR     R0,[R4,#LAYER_TIEMASKA]
            BICS    R3,R3,R0            ;clear tied lanes
            LDR     R1,[R4,#LAYER_TIEVALA]
            ANDS    R1,R1,R0
            ORRS    R3,R3,R1            ;insert constants
            MOVS    R6,R3               ;R6 = A

            ;---- B = tie(route(cur, routeB)) ----
            MOV     R0,R10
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
            TST     R0,R0               ;no AND lanes -> skip
            BEQ     EL_Or
            MOVS    R1,R6
            ANDS    R1,R1,R3            ;A AND B
            ANDS    R1,R1,R0
            ORRS    R5,R5,R1
EL_Or       LDR     R0,[R4,#LAYER_OP_OR]
            TST     R0,R0
            BEQ     EL_Xor
            MOVS    R1,R6
            ORRS    R1,R1,R3            ;A OR B
            ANDS    R1,R1,R0
            ORRS    R5,R5,R1
EL_Xor      LDR     R0,[R4,#LAYER_OP_XOR]
            TST     R0,R0
            BEQ     EL_Nor
            MOVS    R1,R6
            EORS    R1,R1,R3            ;A XOR B
            ANDS    R1,R1,R0
            ORRS    R5,R5,R1
EL_Nor      LDR     R0,[R4,#LAYER_OP_NOR]
            TST     R0,R0
            BEQ     EL_Nand
            MOVS    R1,R6
            ORRS    R1,R1,R3
            MVNS    R1,R1               ;NOT (A OR B)
            ANDS    R1,R1,R0
            ORRS    R5,R5,R1
EL_Nand     LDR     R0,[R4,#LAYER_OP_NAND]
            TST     R0,R0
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
            TST     R0,R0
            BEQ     EL_Store
            LSRS    R1,R0,#1
            ANDS    R1,R1,R0            ;R1 = in (operand lanes)
            MOVS    R2,R6
            ANDS    R2,R2,R1            ;A AND in
            ANDS    R1,R1,R3            ;B AND in
            ADDS    R2,R2,R1            ;the actual addition
            ANDS    R2,R2,R0            ;keep the ADD lanes
            ORRS    R5,R5,R2

            ;---- next[j] = R5; next slice ----
EL_Store    LDR     R0,[SP,#EL_J]
            LSLS    R1,R0,#2
            MOV     R2,R11
            STR     R5,[R2,R1]          ;next[j] = result
            ADDS    R4,R4,#LAYER_SIZE   ;next slice
            ADDS    R0,R0,#1            ;j++
            STR     R0,[SP,#EL_J]
            MOV     R1,R9
            CMP     R0,R1
            BLO     EL_Slice            ;more words in this layer

            ;---- layer done: swap cur and next ----
            MOV     R0,R10
            MOV     R1,R11
            MOV     R10,R1
            MOV     R11,R0
            B       EL_Layer

EL_Done     MOV     R0,R10              ;return result vector
            ADD     SP,SP,#EL_FRAME
            POP     {R4-R7}
            MOV     R8,R4               ;restore R8-R11
            MOV     R9,R5
            MOV     R10,R6
            MOV     R11,R7
            POP     {R4-R7,PC}
            ENDP

;****************************************************************
; RouteWord (local helper for EvalLayers, no stack use)
;   R3 = OR over groups of ((vec[srcWord] AND mask) shifted by shift)
;   + shift = left, - shift = right
; Input:  R0 = source vector (cur)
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
            LDRH    R2,[R1,#ROUTE_SRCWORD]
            LSLS    R2,R2,#2
            LDR     R7,[R0,R2]          ;R7 = source word
            LDR     R2,[R1,#ROUTE_MASK]
            ANDS    R7,R7,R2            ;pick source bits
            LDRH    R2,[R1,#ROUTE_SHIFT]
            SXTH    R2,R2               ;16-bit signed shift
            CMP     R2,#0
            BLT     RW_Right
            LSLS    R7,R7,R2            ;shift left (or 0)
            B       RW_Merge
RW_Right    RSBS    R2,R2,#0
            LSRS    R7,R7,R2            ;shift right
RW_Merge    ORRS    R3,R3,R7
            ADDS    R1,R1,#ROUTE_SIZE
            B       RW_Loop
RW_Done     BX      LR
            ENDP


;****************************************************************
; ROUTING
;****************************************************************
; RouteLayer1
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
        LDRH    R5,[R2,#4]      ; signed shift (int16_t now)
        SXTH    R5,R5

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
