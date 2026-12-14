;TTL FPGA Logic Emulator Test
;****************************************************************
;Tests packed parallel gate evaluation and bit-routing routines
;for a Cortex-M0+ based digital logic emulator.
;
;Name: Shaurya Gupta
;Class: CMPE-250
;****************************************************************

            THUMB
			PRESERVE8
            OPT     64

;****************************************************************
; EQUates
;****************************************************************

; KL05 vector table
VECTOR_TABLE_SIZE   EQU     0x000000C0
VECTOR_SIZE         EQU     4

; Stack
SSTACK_SIZE         EQU     0x00000100

GATE_POINTER		EQU		0
ROUTE_POINTER		EQU		4
ROUTECOUNT_POINTER	EQU		4
	
GATE_INCREMENT		EQU		4
ROUTE_INCREMENT		EQU		8
ROUTE_SHIFT			EQU		4

;****************************************************************
; Program Code
;****************************************************************
		
		AREA    MyCode,CODE,READONLY
            
			IMPORT main
            EXPORT SolveLayer2
			EXPORT RouteLayer1

			EXPORT  Reset_Handler

Reset_Handler
        LDR     R0,=0x1FFFFC00
        LDR     R1,=0x20000000      ; example end address

        MOVS    R2,#0

ClearRAM
        CMP     R0,R1
        BHS     ClearDone

        STR     R2,[R0,#0]
        ADDS    R0,R0,#4
        B       ClearRAM

ClearDone
        BL      main
        B       .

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
; Vector Table
;****************************************************************

            AREA    RESET,DATA,READONLY

            EXPORT  __Vectors
            EXPORT  __Vectors_End
            EXPORT  __Vectors_Size

__Vectors
            DCD     __initial_sp
            DCD     Reset_Handler

            SPACE   (VECTOR_TABLE_SIZE - (2 * VECTOR_SIZE))

__Vectors_End

__Vectors_Size EQU     __Vectors_End - __Vectors

            ALIGN


;****************************************************************
; Constants
;****************************************************************

            AREA    MyConst,DATA,READONLY
            ALIGN

; Operation masks used by SolveLayer2
;
; Each bit selects which packed output lane uses that operation.

OpMasksTest
        DCD     0x0000000F      ; AND lanes 0-3
        DCD     0x00000000      ; OR
        DCD     0x000000F0      ; XOR lanes 4-7
        DCD     0x00000000      ; NOR
        DCD     0x00000000      ; NAND


RouteToA
        DCD     0x00000003      ; bits 0,1
        DCD     0               ; no shift

        DCD     0x00000030      ; bits 4,5
        DCD     -2              ; shift right 2


RouteToB
        DCD     0x00000003      ; bits 0,1
        DCD     4               ; shift left 4

        DCD     0x00000030      ; bits 4,5
        DCD     0               ; no shift


;****************************************************************
; Stack
;****************************************************************

            AREA    |.ARM.__at_0x1FFFFC00|,DATA,READWRITE,ALIGN=3

            EXPORT  __initial_sp

Stack_Mem
            SPACE   SSTACK_SIZE

__initial_sp


;****************************************************************
; Variables
;****************************************************************

            AREA    MyData,DATA,READWRITE

; No RAM variables currently required.


;****************************************************************

            END