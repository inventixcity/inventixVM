; Hello World in Inventix Assembly

; H
MOV AX, 0x0E48 
INT 0x10       

; e
MOV AX, 0x0E65 
INT 0x10       

; l
MOV AX, 0x0E6C 
INT 0x10       

; l
MOV AX, 0x0E6C 
INT 0x10       

; o
MOV AX, 0x0E6F 
INT 0x10       

; Space
MOV AX, 0x0E20 
INT 0x10       

; W
MOV AX, 0x0E57 
INT 0x10       

; o
MOV AX, 0x0E6F 
INT 0x10       

; r
MOV AX, 0x0E72 
INT 0x10       

; l
MOV AX, 0x0E6C 
INT 0x10       

; d
MOV AX, 0x0E64 
INT 0x10       

; Test branching
MOV AX, 0x0005 
CMP AX, 0x0005  ; AX - 5 == 0 -> Equal
JE done         ; Jump to done
HLT             ; Should skip

done:          
MOV AX, 0x4C00  ; Exit (AH=4C)
INT 0x21       
