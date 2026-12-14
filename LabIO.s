            TTL Lab 10/12 I/O routines (UART0 + PIT) for the emulator
;****************************************************************
;Your own Lab 10 / Lab 12 routines, copied unchanged from
;Exercise12_ASM.s so the emulator can reuse them:
;  Init_UART0_IRQ, UART0_IRQHandler (UART0_ISR), Init_PIT_IRQ,
;  InitQueue, Enqueue, Dequeue, PutChar, GetChar, CheckChar,
;  DIVU, GetStringSB, PutStringSB, PutNumU(B), PutNumHex
;Added for C callers (see end of code):
;  CharCount: returns number of received characters waiting in R0
;  (CheckChar reports through the Z flag only, which C cannot see)
;
;Name:  Shaurya Gupta
;Class: CMPE-250
;****************************************************************
;Assembler directives
            THUMB
            GBLL  MIXED_ASM_C
MIXED_ASM_C SETL  {TRUE}
            OPT    64  ;Turn on listing macro expansions
;****************************************************************
;Include files
            GET  MKL05Z4.s
            OPT  1   ;Turn on listing
;****************************************************************
;EQUates

;---------------------------------------------------------------
;NVIC_ICER
;31-00:CLRENA=masks for HW IRQ sources;
;             read:   0 = unmasked;   1 = masked
;             write:  0 = no effect;  1 = mask
;12:UART0 IRQ mask
NVIC_ICER_UART0_MASK  EQU  UART0_IRQ_MASK
;---------------------------------------------------------------
;NVIC_ICPR
;31-00:CLRPEND=pending status for HW IRQ sources;
;             read:   0 = not pending;  1 = pending
;             write:  0 = no effect;
;                     1 = change status to not pending
;12:UART0 IRQ pending status
NVIC_ICPR_UART0_MASK  EQU  UART0_IRQ_MASK
;---------------------------------------------------------------
;NVIC_IPR0-NVIC_IPR7
;2-bit priority:  00 = highest; 11 = lowest
UART0_IRQ_PRIORITY    EQU  3
NVIC_IPR_UART0_MASK   EQU (3 << UART0_PRI_POS)
NVIC_IPR_UART0_PRI_3  EQU (UART0_IRQ_PRIORITY << UART0_PRI_POS)
;---------------------------------------------------------------
;NVIC_ISER
;31-00:SETENA=masks for HW IRQ sources;
;             read:   0 = masked;     1 = unmasked
;             write:  0 = no effect;  1 = unmask
;12:UART0 IRQ mask
NVIC_ISER_UART0_MASK  EQU  UART0_IRQ_MASK
;---------------------------------------------------------------
;PORTx_PCRn (Port x pin control register n [for pin n])
;___->10-08:Pin mux control (select 0 to 8)
;Use provided PORT_PCR_MUX_SELECT_2_MASK
;---------------------------------------------------------------
;Port B
PORT_PCR_SET_PTB2_UART0_RX  EQU  (PORT_PCR_ISF_MASK :OR: \
                                  PORT_PCR_MUX_SELECT_2_MASK)
PORT_PCR_SET_PTB1_UART0_TX  EQU  (PORT_PCR_ISF_MASK :OR: \
                                  PORT_PCR_MUX_SELECT_2_MASK)
;---------------------------------------------------------------
;SIM_SCGC4
;1->10:UART0 clock gate control (enabled)
;Use provided SIM_SCGC4_UART0_MASK
;---------------------------------------------------------------
;SIM_SCGC5
;1->09:Port A clock gate control (enabled)
;Use provided SIM_SCGC5_PORTA_MASK
;---------------------------------------------------------------
;SIM_SOPT2
;01=27-26:UART0SRC=UART0 clock source select (MCGFLLCLK)
;---------------------------------------------------------------
SIM_SOPT2_UART0SRC_MCGFLLCLK  EQU  \
                                 (1 << SIM_SOPT2_UART0SRC_SHIFT)
;---------------------------------------------------------------
;SIM_SOPT5
; 0->   16:UART0 open drain enable (disabled)
; 0->   02:UART0 receive data select (UART0_RX)
;00->01-00:UART0 transmit data select source (UART0_TX)
SIM_SOPT5_UART0_EXTERN_MASK_CLEAR  EQU  \
                               (SIM_SOPT5_UART0ODE_MASK :OR: \
                                SIM_SOPT5_UART0RXSRC_MASK :OR: \
                                SIM_SOPT5_UART0TXSRC_MASK)
;---------------------------------------------------------------
;UART0_BDH
;    0->  7:LIN break detect IE (disabled)
;    0->  6:RxD input active edge IE (disabled)
;    0->  5:Stop bit number select (1)
;00001->4-0:SBR[12:0] (UART0CLK / [9600 * (OSR + 1)]) 
;UART0CLK is MCGPLLCLK/2
;MCGPLLCLK is 96 MHz
;MCGPLLCLK/2 is 48 MHz
;SBR = 48 MHz / (9600 * 16) = 312.5 --> 312 = 0x138
UART0_BDH_9600  EQU  0x01
;---------------------------------------------------------------
;UART0_BDL
;26->7-0:SBR[7:0] (UART0CLK / [9600 * (OSR + 1)])
;UART0CLK is MCGPLLCLK/2
;MCGPLLCLK is 96 MHz
;MCGPLLCLK/2 is 48 MHz
;SBR = 48 MHz / (9600 * 16) = 312.5 --> 312 = 0x138
UART0_BDL_9600  EQU  0x38
;---------------------------------------------------------------
;UART0_C1
;0-->7:LOOPS=loops select (normal)
;0-->6:DOZEEN=doze enable (disabled)
;0-->5:RSRC=receiver source select (internal--no effect LOOPS=0)
;0-->4:M=9- or 8-bit mode select 
;        (1 start, 8 data [lsb first], 1 stop)
;0-->3:WAKE=receiver wakeup method select (idle)
;0-->2:IDLE=idle line type select (idle begins after start bit)
;0-->1:PE=parity enable (disabled)
;0-->0:PT=parity type (even parity--no effect PE=0)
UART0_C1_8N1  EQU  0x00
;---------------------------------------------------------------
;UART0_C2
;0-->7:TIE=transmit IE for TDRE (disabled)
;0-->6:TCIE=transmission complete IE for TC (disabled)
;0-->5:RIE=receiver IE for RDRF (disabled)
;0-->4:ILIE=idle line IE for IDLE (disabled)
;1-->3:TE=transmitter enable (enabled)
;1-->2:RE=receiver enable (enabled)
;0-->1:RWU=receiver wakeup control (normal)
;0-->0:SBK=send break (disabled, normal)
UART0_C2_T_R  EQU  (UART0_C2_TE_MASK :OR: UART0_C2_RE_MASK)
UART0_C2_T_RI   EQU  (UART0_C2_RIE_MASK :OR: UART0_C2_T_R)
UART0_C2_TI_RI  EQU  (UART0_C2_TIE_MASK :OR: UART0_C2_T_RI)
;---------------------------------------------------------------
;UART0_C3
;0-->7:R8T9=9th data bit for receiver (not used M=0)
;           10th data bit for transmitter (not used M10=0)
;0-->6:R9T8=9th data bit for transmitter (not used M=0)
;           10th data bit for receiver (not used M10=0)
;0-->5:TXDIR=UART_TX pin direction in single-wire mode
;            (no effect LOOPS=0)
;0-->4:TXINV=transmit data inversion (not inverted)
;0-->3:ORIE=overrun IE for OR (disabled)
;0-->2:NEIE=noise error IE for NF (disabled)
;0-->1:FEIE=framing error IE for FE (disabled)
;0-->0:PEIE=parity error IE for PF (disabled)
UART0_C3_NO_TXINV  EQU  0x00
;---------------------------------------------------------------
;UART0_C4
;    0-->  7:MAEN1=match address mode enable 1 (disabled)
;    0-->  6:MAEN2=match address mode enable 2 (disabled)
;    0-->  5:M10=10-bit mode select (not selected)
;01111-->4-0:OSR=over sampling ratio (16)
;               = 1 + OSR for 3 <= OSR <= 31
;               = 16 for 0 <= OSR <= 2 (invalid values)
UART0_C4_OSR_16           EQU  0x0F
UART0_C4_NO_MATCH_OSR_16  EQU  UART0_C4_OSR_16
;---------------------------------------------------------------
;UART0_C5
;  0-->  7:TDMAE=transmitter DMA enable (disabled)
;  0-->  6:Reserved; read-only; always 0
;  0-->  5:RDMAE=receiver full DMA enable (disabled)
;000-->4-2:Reserved; read-only; always 0
;  0-->  1:BOTHEDGE=both edge sampling (rising edge only)
;  0-->  0:RESYNCDIS=resynchronization disable (enabled)
UART0_C5_NO_DMA_SSR_SYNC  EQU  0x00
;---------------------------------------------------------------
;UART0_S1
;0-->7:TDRE=transmit data register empty flag; read-only
;0-->6:TC=transmission complete flag; read-only
;0-->5:RDRF=receive data register full flag; read-only
;1-->4:IDLE=idle line flag; write 1 to clear (clear)
;1-->3:OR=receiver overrun flag; write 1 to clear (clear)
;1-->2:NF=noise flag; write 1 to clear (clear)
;1-->1:FE=framing error flag; write 1 to clear (clear)
;1-->0:PF=parity error flag; write 1 to clear (clear)
UART0_S1_CLEAR_FLAGS  EQU  (UART0_S1_IDLE_MASK :OR: \
                            UART0_S1_OR_MASK :OR: \
                            UART0_S1_NF_MASK :OR: \
                            UART0_S1_FE_MASK :OR: \
                            UART0_S1_PF_MASK)
;---------------------------------------------------------------
;UART0_S2
;1-->7:LBKDIF=LIN break detect interrupt flag (clear)
;             write 1 to clear
;1-->6:RXEDGIF=RxD pin active edge interrupt flag (clear)
;              write 1 to clear
;0-->5:(reserved); read-only; always 0
;0-->4:RXINV=receive data inversion (disabled)
;0-->3:RWUID=receive wake-up idle detect
;0-->2:BRK13=break character generation length (10)
;0-->1:LBKDE=LIN break detect enable (disabled)
;0-->0:RAF=receiver active flag; read-only
UART0_S2_NO_RXINV_BRK10_NO_LBKDETECT_CLEAR_FLAGS  EQU  \
        (UART0_S2_LBKDIF_MASK :OR: UART0_S2_RXEDGIF_MASK)
;---------------------------------------------------------------
;NVIC_ICPR
;31-00:CLRPEND=pending status for HW IRQ sources;
; read: 0 = not pending; 1 = pending
; write: 0 = no effect;
; 1 = change status to not pending
;22:PIT IRQ pending status
NVIC_ICPR_PIT_MASK EQU PIT_IRQ_MASK
;-----------------------------------------------------
;NVIC_IPR0-NVIC_IPR7
;2-bit priority: 00 = highest; 11 = lowest
;--PIT
PIT_IRQ_PRIORITY EQU 0
NVIC_IPR_PIT_MASK EQU (3 << PIT_PRI_POS)
NVIC_IPR_PIT_PRI_0 EQU \
 (PIT_IRQ_PRIORITY << PIT_PRI_POS)
;-----------------------------------------------------
;NVIC_ISER
;31-00:SETENA=masks for HW IRQ sources;
; read: 0 = masked; 1 = unmasked
; write: 0 = no effect; 1 = unmask
;22:PIT IRQ mask
NVIC_ISER_PIT_MASK EQU PIT_IRQ_MASK
;-----------------------------------------------------
PIT_IRQ_PRI EQU 0 ;Highest priority

;PIT_LDVALn: PIT load value register n
;31-00:TSV=timer start value (period in clock cycles - 1)
;Clock ticks for 0.01 s at ~24 MHz count rate
;0.01 s * ~24,000,000 Hz = ~240,000
;TSV = ~240,000 - 1
;Clock ticks for 0.01 s at 23,986,176 Hz count rate
;0.01 s * 23,986,176 Hz = 239,862
;TSV = 239,862 - 1
PIT_LDVAL_10ms EQU 239861
;-----------------------------------------------------
;PIT_MCR: PIT module control register
;1-->0:FRZ=freeze (continue'/stop in debug mode)
;0-->1:MDIS=module disable (PIT section)
; RTI timer not affected
; must be enabled before any other PIT setup
PIT_MCR_EN_FRZ EQU PIT_MCR_FRZ_MASK

;-----------------------------------------------------
;PIT_TCTRLn: PIT timer control register n
;0-->2:CHN=chain mode (enable)
;1-->1:TIE=timer interrupt enable
;1-->0:TEN=timer enable
PIT_TCTRL_CH_IE EQU (PIT_TCTRL_TEN_MASK :OR: \
 PIT_TCTRL_TIE_MASK)
;----------------------------------------------------- 

MAX_STRING EQU	79

; Queue structure
IN_PTR      EQU 0
OUT_PTR     EQU 4
BUF_STRT    EQU 8
BUF_PAST    EQU 12
BUF_SIZE    EQU 16
NUM_ENQD    EQU 17

; Queue structure sizes
Q_BUF_SZ EQU 4 ;Room for 4 characters
TX_BUF_SZ EQU 255 ;transmit queue: max for byte-sized counts
Q_REC_SZ EQU 18
;Characters
CR          EQU     0x0D
LF          EQU     0x0A
NULL        EQU     0x00
;****************************************************************
;Program
            AREA    MyCode,CODE,READONLY
            EXPORT  Init_UART0_IRQ
            EXPORT  UART0_IRQHandler
            EXPORT  Init_PIT_IRQ
            EXPORT  InitQueue
            EXPORT  Enqueue
            EXPORT  Dequeue
            EXPORT  PutChar
            EXPORT  GetChar
            EXPORT  CheckChar
            EXPORT  CharCount
            EXPORT  DIVU
            EXPORT  GetStringSB
            EXPORT  PutStringSB
            EXPORT  PutNumUB
            EXPORT  PutNumHex
            ALIGN

; Init_UART0_Polling
;
; description:
; initializes UART0 for polled serial I/O through Port B pins
; PTB1 (TX) and PTB2 (RX), using 9600 baud and 8N1 format.
;
; input:
; None
;
; output:
; None
;
; modifies:
; LR, PC, PSR
; All general-purpose registers are restored before return.

Init_UART0_IRQ   PROC {}
        PUSH    {R0-R3,LR}


; Initialize receive queue
        LDR     R0,=RxQBuffer
        LDR     R1,=RxQRecord
        MOVS    R2,#80
        BL      InitQueue


; Initialize transmit queue
; 255 = the most a queue can hold (BUF_SIZE and NUM_ENQD are bytes).
; Big enough for a whole status print, so main() doesn't block in
; PutChar while 9600 baud drains it (blocking = missed ticks).
        LDR     R0,=TxQBuffer
        LDR     R1,=TxQRecord
        MOVS    R2,#TX_BUF_SZ
        BL      InitQueue


; Select MCGFLLCLK for UART0
        LDR     R0,=SIM_SOPT2
        LDR     R1,=SIM_SOPT2_UART0SRC_MASK
        LDR     R2,[R0,#0]
        BICS    R2,R2,R1

        LDR     R1,=SIM_SOPT2_UART0SRC_MCGFLLCLK
        ORRS    R2,R2,R1
        STR     R2,[R0,#0]


; UART0 external connections
        LDR     R0,=SIM_SOPT5
        LDR     R1,=SIM_SOPT5_UART0_EXTERN_MASK_CLEAR
        LDR     R2,[R0,#0]
        BICS    R2,R2,R1
        STR     R2,[R0,#0]

; Enable UART0 clock
        LDR     R0,=SIM_SCGC4
        LDR     R1,=SIM_SCGC4_UART0_MASK
        LDR     R2,[R0,#0]
        ORRS    R2,R2,R1
        STR     R2,[R0,#0]


; Enable Port B clock
        LDR     R0,=SIM_SCGC5
        LDR     R1,=SIM_SCGC5_PORTB_MASK
        LDR     R2,[R0,#0]
        ORRS    R2,R2,R1
        STR     R2,[R0,#0]

; PTB2 = UART0 RX
        LDR     R0,=PORTB_PCR2
        LDR     R1,=PORT_PCR_SET_PTB2_UART0_RX
        STR     R1,[R0,#0]


; PTB1 = UART0 TX
        LDR     R0,=PORTB_PCR1
        LDR     R1,=PORT_PCR_SET_PTB1_UART0_TX
        STR     R1,[R0,#0]


; Disable transmitter/receiver while configuring
        LDR     R0,=UART0_BASE

        ; read UART0_C2
        ; clear TE and RE bits
        ; write UART0_C2 back using STRB

        LDRB    R2,[R0,#UART0_C2_OFFSET]
        MOVS    R1,#UART0_C2_T_R
        BICS    R2,R2,R1
        STRB    R2,[R0,#UART0_C2_OFFSET]

; Configure NVIC priority
        LDR     R0,=UART0_IPR
        LDR     R2,=NVIC_IPR_UART0_PRI_3
        LDR     R3,[R0,#0]
        ORRS    R3,R3,R2
        STR     R3,[R0,#0]


; clear pending UART0 IRQ
        LDR     R0,=NVIC_ICPR
        LDR     R1,=NVIC_ICPR_UART0_MASK
        STR     R1,[R0,#0]


; enable UART0 IRQ
        LDR     R0,=NVIC_ISER
        LDR     R1,=NVIC_ISER_UART0_MASK
        STR     R1,[R0,#0]


; Configure UART0
        LDR     R0,=UART0_BASE

; baud upper
        MOVS    R1,#UART0_BDH_9600
        STRB    R1,[R0,#UART0_BDH_OFFSET]

; baud lower
        MOVS    R1,#UART0_BDL_9600
        STRB    R1,[R0,#UART0_BDL_OFFSET]

; 8N1
        MOVS    R1,#UART0_C1_8N1
        STRB    R1,[R0,#UART0_C1_OFFSET]

; C3
        MOVS    R1,#UART0_C3_NO_TXINV
        STRB    R1,[R0,#UART0_C3_OFFSET]

; C4
        MOVS    R1,#UART0_C4_NO_MATCH_OSR_16
        STRB    R1,[R0,#UART0_C4_OFFSET]

; C5
        MOVS    R1,#UART0_C5_NO_DMA_SSR_SYNC
        STRB    R1,[R0,#UART0_C5_OFFSET]

; clear S1 flags
        MOVS    R1,#UART0_S1_CLEAR_FLAGS
        STRB    R1,[R0,#UART0_S1_OFFSET]

; S2
        MOVS    R1,#UART0_S2_NO_RXINV_BRK10_NO_LBKDETECT_CLEAR_FLAGS
        STRB    R1,[R0,#UART0_S2_OFFSET]


; Enable transmitter, receiver, receive interrupt
; TIE stays OFF initially
        MOVS    R1,#UART0_C2_T_RI
        STRB    R1,[R0,#UART0_C2_OFFSET]


        POP     {R0-R3,PC}
        ENDP


;UART0_IRQHandler
;Inputs char to start pointer of record
;Input R0 QPointer R1 QRecord

UART0_IRQHandler	PROC {}
UART0_ISR      

        ; save any registers YOU use here
		PUSH	{LR}
        ; check transmit side
		LDR		R0,=UART0_BASE
		
		; if TIE enabled and TDRE set:
		
        ;     dequeue from TxQRecord
        ;     if successful -> write byte to UART0_D
        ;     if queue empty -> disable TIE
		
		LDRB	R1,[R0,#UART0_C2_OFFSET]
		MOVS	R2,#UART0_C2_TIE_MASK
		ANDS    R1,R1,R2
		BEQ		SkipTX
		
		LDRB	R1,[R0,#UART0_S1_OFFSET]
		MOVS	R2,#UART0_S1_TDRE_MASK
		ANDS    R1,R1,R2
		BEQ		SkipTX
		
		LDR		R1,=TxQRecord
		BL		Dequeue
		BCS		TxEmpty
		
		LDR     R1,=UART0_BASE
        STRB    R0,[R1,#UART0_D_OFFSET]
        B       SkipTX

TxEmpty
		LDR     R1,=UART0_BASE
        MOVS    R2,#UART0_C2_T_RI
        STRB    R2,[R1,#UART0_C2_OFFSET]

        ; check receive side
        ; if RDRF set:
        ;     read UART0_D
        ;     enqueue into RxQRecord

SkipTX
		LDR		R0,=UART0_BASE
		LDRB	R1,[R0,#UART0_S1_OFFSET]
		MOVS	R2,#UART0_S1_RDRF_MASK
		ANDS    R1,R1,R2
		BEQ		Ending

        LDRB    R0,[R0,#UART0_D_OFFSET]
		LDR		R1,=RxQRecord
		BL		Enqueue

Ending
        ; restore registers
		POP     {PC}
        ENDP


			
Init_PIT_IRQ    PROC    {}
                PUSH    {R0-R3,LR}

                ;Lock for PIT module
                LDR R0,=SIM_SCGC6
                LDR R1,=SIM_SCGC6_PIT_MASK
                LDR R2,[R0,#0]
                ORRS R2,R2,R1
                STR R2,[R0,#0]
                
                ;Disable PIT timer 0
                LDR R0,=PIT_CH0_BASE
                LDR R1,=PIT_TCTRL_TEN_MASK
                LDR R2,[R0,#PIT_TCTRL_OFFSET]
                BICS R2,R2,R1
                STR R2,[R0,#PIT_TCTRL_OFFSET]

                ;Set PIT interrupt priority
                LDR R0,=PIT_IPR
                LDR R1,=NVIC_IPR_PIT_MASK
                LDR R3,[R0,#0]
                BICS R3,R3,R1
                STR R3,[R0,#0]

                ;Clear any pending PIT interrupts
                LDR R0,=NVIC_ICPR
                LDR R1,=NVIC_ICPR_PIT_MASK
                STR R1,[R0,#0]

                ;Unmask PIT interrupts
                LDR R0,=NVIC_ISER
                LDR R1,=NVIC_ISER_PIT_MASK
                STR R1,[R0,#0]

                ;Enable PIT module
                LDR R0,=PIT_BASE
                LDR R1,=PIT_MCR_EN_FRZ
                STR R1,[R0,#PIT_MCR_OFFSET]
                ;Set PIT timer 0 period for 0.01 s
                LDR R0,=PIT_CH0_BASE
                LDR R1,=PIT_LDVAL_10ms
                STR R1,[R0,#PIT_LDVAL_OFFSET]
                ;Enable PIT timer 0 interrupt
                LDR R1,=PIT_TCTRL_CH_IE
                STR R1,[R0,#PIT_TCTRL_OFFSET]
				
				;Clear PIT Channel 0 interrupt
				LDR R0,=PIT_CH0_BASE
				LDR R1,=PIT_TFLG_TIF_MASK
				STR R1,[R0,#PIT_TFLG_OFFSET]

                POP    {R0-R3,PC}
                ENDP


;InitQueue
;Inputs char to start pointer of record
;Input R0 QPointer R1 QRecord

InitQueue   PROC {}
            PUSH    {R0-R3,LR}

            STR     R0,[R1,#IN_PTR]
            STR     R0,[R1,#OUT_PTR]
            STR     R0,[R1,#BUF_STRT]

            ADDS    R0,R0,R2
            STR     R0,[R1,#BUF_PAST]
            STRB    R2,[R1,#BUF_SIZE]

            MOVS    R0,#0
            STRB    R0,[R1,#NUM_ENQD]

            POP     {R0-R3,PC}
            ENDP


;Dequeque
;Inputs char to start pointer of record
;Input R0 character R1 QRecord
;Return C flag for full queue

Enqueue     PROC {}

            PUSH    {R0,R2-R4,LR}

            ; R0 = character
            ; R1 = QRecord

            LDRB    R3,[R1,#NUM_ENQD]
            LDRB    R4,[R1,#BUF_SIZE]

            CMP     R3,R4
            BEQ     EnqueueFull

            ; store character at IN_PTR
            LDR     R2,[R1,#IN_PTR]
            STRB    R0,[R2,#0]

            ; advance IN_PTR
            ADDS    R2,R2,#1
			
            ; wrap if IN_PTR == BUF_PAST
            LDR     R4,[R1,#BUF_PAST]
            CMP     R2,R4
            BNE     EnqueueNoWrap

            LDR     R2,[R1,#BUF_STRT]

EnqueueNoWrap
            STR     R2,[R1,#IN_PTR]

            ; NUM_ENQD++
            ADDS    R3,R3,#1
            STRB    R3,[R1,#NUM_ENQD]

            ; C = 0
            MRS     R2,APSR
            MOVS    R3,#0x20
            LSLS    R3,R3,#24
            BICS    R2,R2,R3
            MSR     APSR,R2

            POP     {R0,R2-R4,PC}


EnqueueFull
            ; C = 1
            MRS     R2,APSR
            MOVS    R3,#0x20
            LSLS    R3,R3,#24
            ORRS    R2,R2,R3
            MSR     APSR,R2

            POP     {R0,R2-R4,PC}

			ENDP


;Dequeque
;Returns char from end pointer of record
;Input R1 QRecord
;Return to R0

Dequeue     PROC {}

            PUSH    {R1-R4,LR}

            ; R1 = QRecord

            LDRB    R3,[R1,#NUM_ENQD]

            CMP     R3,#0
            BEQ     DequeueEmpty

            ; get character at OUT_PTR
            LDR     R2,[R1,#OUT_PTR]
            LDRB    R0,[R2,#0]

            ; advance OUT_PTR
            ADDS    R2,R2,#1

            ; wrap?
            LDR     R4,[R1,#BUF_PAST]
            CMP     R2,R4
            BNE     DequeueNoWrap

            LDR     R2,[R1,#BUF_STRT]

DequeueNoWrap
            STR     R2,[R1,#OUT_PTR]

            ; NUM_ENQD--
            SUBS    R3,R3,#1
            STRB    R3,[R1,#NUM_ENQD]

            ; C = 0 
            MRS     R2,APSR
            MOVS    R3,#0x20
            LSLS    R3,R3,#24
            BICS    R2,R2,R3
            MSR     APSR,R2

            POP     {R1-R4,PC}


DequeueEmpty
            ; C = 1
            MRS     R2,APSR
            MOVS    R3,#0x20
            LSLS    R3,R3,#24
            ORRS    R2,R2,R3
            MSR     APSR,R2

            POP     {R1-R4,PC}

            ENDP


PutChar     PROC    {}
            PUSH    {R1,R2,LR}
Put         CPSID   I

            LDR     R1,=TxQRecord
	    BL      Enqueue

	    CPSIE   I

	    BCS     Put

            LDR     R1,=UART0_BASE
            MOVS    R2,#UART0_C2_TI_RI
            STRB     R2,[R1,#UART0_C2_OFFSET]
            POP     {R1,R2,PC}
            ENDP


;GetChar
;
; Description:
; reads one character from the terminal using UART0 polling.
;
; input:
; none
;
; output:
; R0 = unsigned byte ASCII character received
;
; modifies:
; R0, LR, PC, PSR
; All other general-purpose registers are preserved.

GetChar     PROC	{}
            PUSH    {R1,LR}

GCloop      LDR R1,=RxQRecord
            BL Dequeue

            BCS GCloop

            POP {R1,PC}
            ENDP


;DIVU SUBROUTINE	

DIVU        PROC    {}
            PUSH   {R2,R3,R4,LR}

            ; Check if divisor is zero
            CMP     R0,#0
            BEQ     DIVUbyzero

            ; valid division: binary long division (shift-subtract),
            ; 32 steps whatever the size of the numbers.
            ; (Repeated subtraction took up to dividend/divisor loops:
            ; 16,777,200 / 10 was 1.7 million loops, about 0.2 s.)
            ; R1 = dividend in, shifted out one bit per step
            ; R2 = quotient, R3 = remainder, R4 = steps left
            MOVS    R2,#0       ; quotient = 0
            MOVS    R3,#0       ; remainder = 0
            MOVS    R4,#32      ; 32 bits
DIVUloop
            LSLS    R1,R1,#1    ; next dividend bit -> C
            ADCS    R3,R3,R3    ; remainder = remainder*2 + bit
            BCS     DIVUsub     ; 33-bit remainder: surely >= divisor
            LSLS    R2,R2,#1    ; quotient = quotient*2
            CMP     R3,R0
            BLO     DIVUnext    ; remainder < divisor: bit = 0
            SUBS    R3,R3,R0    ; remainder -= divisor
            ADDS    R2,R2,#1    ; bit = 1
            B       DIVUnext
DIVUsub     LSLS    R2,R2,#1
            SUBS    R3,R3,R0
            ADDS    R2,R2,#1
DIVUnext    SUBS    R4,R4,#1
            BNE     DIVUloop
            MOVS    R1,R3       ; remainder out in R1

DIVUend
; the following lines are to clear c flag

            ; store quotient and remainder
            MOV     R0,R2       ; move quotient to R0

            ; Read APSR
            MRS     R3,APSR

            MOVS    R4,#2_00100000    
            LSLS    R4,R4,#24

            ; complement mask
            MVNS    R4,R4      

            ; clear C flag with not affecting other flags
            ANDS    R3,R3,R4    

            ; Write modified value back to APSR
            MSR     APSR,R3

            POP     {R2,R3,R4,PC}
			

DIVUbyzero
; the following lines are to set c flag

            ; Read APSR
            MRS     R3,APSR

            MOVS    R4,#2_00100000    
            LSLS    R4,R4,#24

            ; set C flag with not affecting other flags
            ORRS    R3,R3,R4    

            ; Write modified value back to APSR
            MSR     APSR,R3

            POP     {R2,R3,R4,PC}

            ENDP    ;DIVU


			
;>>>>>   end subroutine code <<<<<

;GetStringPB
;R0 = pointer
;R1 = capacity

GetStringSB     PROC  {}

            PUSH    {R0-R6,LR}

            MOVS    R4,R0          ; R4 = current buffer base address
            MOVS    R5,R1          ; R5 = total buffer capacity
            MOVS    R6,#0          ; R6 = number of stored characters

            SUBS    R5,R5,#1       ; reserve one byte for null terminator

GetLoop
            BL      GetChar        ; read one character into R0

            CMP     R0,#CR         ; was Enter pressed?
            BEQ     Done           ; yes: finish input

            CMP     R6,R5          ; has maximum storable length been reached?
            BHS     GetLoop        ; yes: discard character and keep reading
			
	    CMP		R0,#0x08
	    BEQ		BackSpace
			
	    CMP		R0,#0x1F
	    BLS		GetLoop
			
	    CMP		R0,#0x7F
	    BEQ		GetLoop
			
            STRB    R0,[R4,R6]     ; store character at buffer[count]

            BL      PutChar        ; echo accepted character to terminal

            ADDS    R6,R6,#1       ; increment stored character count
            B       GetLoop        ; continue reading input

BackSpace	
		CMP 	R6,#0
		BEQ 	GetLoop
			
		SUBS	R6,R6,#1
			
		MOVS	R0,#0x08
		BL		PutChar
			
		MOVS    R0,#0
		STRB    R0,[R4,R6]
		B       GetLoop
			
Done
            MOVS    R0,#0          ; null character
            STRB    R0,[R4,R6]     ; null terminate the string

            MOVS    R0,#CR
            BL      PutChar        ; output carriage return

            MOVS    R0,#LF
            BL      PutChar        ; output line feed

            POP     {R0-R6,PC}

            ENDP


; PutStringSB
; Input:
;   R0 = address of string buffer
;   R1 = buffer capacity in bytes
; Output:
;   None

PutStringSB     PROC  {}

            PUSH    {R0,R1,R4-R6,LR}

            MOVS    R4,R0          ; R4 = current string pointer
            MOVS    R5,R1          ; R5 = maximum buffer capacity
            MOVS    R6,#0          ; R6 = number of characters processed

PutLoop
            CMP     R6,R5          ; reached maximum buffer capacity?
            BEQ     PutDone        ; yes: stop

            LDRB    R0,[R4,#0]     ; load current character

            CMP     R0,#0          ; null terminator reached?
            BEQ     PutDone        ; yes: stop

            BL      PutChar        ; output current character

            ADDS    R4,R4,#1       ; advance to next character
            ADDS    R6,R6,#1       ; increment character count

            B       PutLoop        ; continue through string

PutDone
            POP     {R0,R1,R4-R6,PC}

            ENDP	


			
;PutNumULoop	
;calls PutChar
;prints integer by turning to ascii
;R0 input number
PutNumUB
PutNumU    PROC    {}

            PUSH    {R0-R3,R5,LR}

            MOVS    R1,R0          ; R1 = current number
            MOVS    R5,#0          ; number of digits pushed

            ; special case: input = 0
            CMP     R1,#0
            BNE     DivLoop

            MOVS    R0,#0x30       ; ASCII '0'
            BL      PutChar
            B       PutNumUEND


DivLoop
            MOVS    R0,#10
            BL      DIVU

            ; DIVU :
            ; R0 = quotient
            ; R1 = remainder

            MOVS    R3,R0          ; save quotient
			
			MOVS	R0,#0x30
            ADDS    R0,R0,R1    ; remainder -> ASCII
            PUSH    {R0}            ; save digit on stack
            ADDS    R5,R5,#1        ; digit count++

            MOVS    R1,R3           ; quotient becomes next dividend

            CMP     R3,#0           ; quotient == 0?
            BNE     DivLoop


PutNumULoop
            POP     {R0}
            BL      PutChar

            SUBS    R5,R5,#1
            BNE     PutNumULoop


PutNumUEND
            POP     {R0-R3,R5,PC}

            ENDP


				
;PutNumHex	
;calls PutChar
;prints integer by turning to ascii
;R0 input number			
				
PutNumHex			
PutHexU     PROC    {}

            PUSH    {R0-R3,R5,LR}

            MOVS    R1,R0
            MOVS    R5,#8

DivLoopHex
            MOVS    R0,#16
            BL      DIVU

            MOVS    R3,R0

            CMP     R1,#10
            BHS     ToHex

            MOVS    R0,#0x30
            ADDS    R0,R0,R1
            B       PushDigit

ToHex
            SUBS    R1,R1,#10
            MOVS    R0,#0x41
            ADDS    R0,R0,R1

PushDigit
            PUSH    {R0}

            MOVS    R1,R3

            SUBS    R5,R5,#1
            BNE     DivLoopHex

            MOVS    R5,#8

PutHexULoop
            POP     {R0}
            BL      PutChar

            SUBS    R5,R5,#1
            BNE     PutHexULoop

            POP     {R0-R3,R5,PC}
			ENDP


;CheckChar
;checks if any character in the recieve queue
;it checks if the end pointer has 0
;if a char  in queue, Z  = 1, else Z = 0
CheckChar       PROC    {}
                PUSH    {R0-R1,LR} 

                LDR     R0,=RxQRecord
                LDRB    R1,[R0,#NUM_ENQD]
                CMP     R1,#0
                POP     {R0-R1,PC}
                BX      LR 
                ENDP             


;CharCount (added for C)
;Returns how many received characters are waiting in RxQ.
;C prototype: UInt32 CharCount(void)
;Output: R0 = NUM_ENQD of RxQRecord (0 = nothing to read)
CharCount       PROC    {}
                LDR     R0,=RxQRecord
                LDRB    R0,[R0,#NUM_ENQD]
                BX      LR
                ENDP

            ALIGN
;****************************************************************
;Variables
            AREA    MyData,DATA,READWRITE
        ALIGN
RxQRecord
        SPACE   Q_REC_SZ
RxQBuffer
        SPACE   80
        ALIGN
TxQRecord
        SPACE   Q_REC_SZ
TxQBuffer
        SPACE   TX_BUF_SZ
        ALIGN
;****************************************************************
            END
