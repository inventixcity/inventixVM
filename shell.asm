; Inventix Shell v1.0
; Supports: run, cls, exit

JMP start

msg_prompt: DB "> ", 0
msg_start:  DB "Inventix Shell. Type code. 'run' to execute. 'cls' to clear. 'exit' to quit.", 0x0A, 0
msg_error:  DB "Error", 0x0A, 0

; Variables
; 0x0080: Code Offset (Word)

start:
    ; Init Offset = 0
    MOV AX, 0
    MOV [0x0080], AX
    
    ; Print Banner
    MOV DX, msg_start
    MOV AH, 0x09
    INT 0x21

loop:
    ; Print Prompt
    MOV DX, msg_prompt
    MOV AH, 0x09
    INT 0x21
    
    ; Read Line
    MOV DX, 0x1000
    CALL read_line
    
    ; Check for 'exit' (e=65, x=78, i=69, t=74hex? No, values below)
    ; e=0x65, x=0x78, i=0x69, t=0x74
    ; 0x1000: 'ex' -> 0x7865 (LE)
    ; 0x1002: 'it' -> 0x7469
    ; 0x1004: 0
    
    MOV AX, [0x1000]
    CMP AX, 0x7865
    JNE check_run
    MOV AX, [0x1002]
    CMP AX, 0x7469
    JNE check_run
    
    ; Exit
    MOV AH, 0x4C
    INT 0x21

check_run:
    ; Check 'run' (r=0x72, u=0x75, n=0x6E)
    ; 0x1000: 'ru' -> 0x7572
    ; 0x1002: 'n\0' -> 0x006E
    
    MOV AX, [0x1000]
    CMP AX, 0x7572
    JNE check_cls
    
    MOV AX, [0x1002]
    CMP AX, 0x006E
    JNE check_cls
    
    ; Execute
    CALL 0x4000
    JMP loop

check_cls:
    ; Check 'cls' (c=0x63, l=0x6C, s=0x73)
    ; 0x1000: 'cl' -> 0x6C63
    ; 0x1002: 's\0' -> 0x0073
    
    MOV AX, [0x1000]
    CMP AX, 0x6C63
    JNE assemble_line
    
    MOV AX, [0x1002]
    CMP AX, 0x0073
    JNE assemble_line
    
    ; Clear
    MOV AX, 0
    MOV [0x0080], AX
    JMP loop

assemble_line:
    ; Check empty line
    MOV AX, [0x1000]
    CMP AX, 0
    JE loop

    ; Assemble 0x1000 -> 0x4000 + Offset
    MOV DX, 0x1000
    
    MOV CX, 0x4000
    MOV AX, [0x0080]
    ADD CX, AX
    
    INT 0xFF ; ASM -> Writes size to AX
    
    ; Update Offset
    MOV BX, [0x0080]
    ADD BX, AX
    MOV [0x0080], BX
    
    JMP loop


; --- Helper Functions ---

read_line:
    PUSH BX
    PUSH DX
    
    MOV BX, DX 
    
read_char:
    MOV AH, 0x00
    INT 0x16 ; Read Key
    
    CMP AL, 0x03 ; Ctrl+C check
    JE read_exit
    
    CMP AL, 0x0D ; Enter
    JE read_done
    
    ; Echo
    PUSH AX
    MOV AH, 0x0E
    INT 0x10
    POP AX
    
    ; Store [BX] = AL
    STBA
    ADD BX, 1
    JMP read_char
    
read_done:
    MOV AX, 0
    STBA 
    
    ; Print newline
    MOV AX, 0x0E0A
    INT 0x10
    
    POP DX
    POP BX
    RET

read_exit:
    MOV AH, 0x4C
    INT 0x21
