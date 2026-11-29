; Draw one 64x64 probability field and its point annotations.
; Input at 0x6000: 4096 probability bytes, then 64 point records at 0x7000.
; An optional 4096-byte mask may follow at 0x7100; nonzero cells are painted
; amber (0xf4) to mark where the INT8 model disagrees with FP32.
JMP start
; Reserve low memory for the timer (0x40) and keyboard (0x60).
DB "................................"
DB "................................"
DB "................................"

palette: DB 0x32, 0x2e, 0x29, 0x25, 0x25, 0x45, 0x66, 0x8a
cursor: DB 0, 0
ink: DB 0, 0
point: DB 0, 0
flags: DB 0, 0
center: DB 0, 0
column: DB 0, 0
packed: DB 0, 0
axis_ink: DB 0, 0
diag_ink: DB 0, 0

start:
    MOV AX, 0x0013
    INT 0x10
    MOV AX, 0x6000
cell:
    MOV [cursor], AX
    PUSH AX
    POP BX
    LDBA
    PUSH AX
    SHR AX, 5
    ADD AX, palette
    PUSH AX
    POP BX
    LDBA
    MOV [ink], AX
    POP AX
    CMP AX, 128
    JL paint

    ; Trace the class-1 side of each crossing. Never wrap at row edges.
    MOV AX, [cursor]
    AND AX, 63
    CMP AX, 0
    JE east
    MOV AX, [cursor]
    SUB AX, 1
    CALL probability
    JL contour
east:
    MOV AX, [cursor]
    AND AX, 63
    CMP AX, 63
    JE north
    MOV AX, [cursor]
    ADD AX, 1
    CALL probability
    JL contour
north:
    MOV AX, [cursor]
    CMP AX, 0x6040
    JL south
    SUB AX, 64
    CALL probability
    JL contour
south:
    MOV AX, [cursor]
    CMP AX, 0x6fc0
    JL below
    JMP paint
below:
    ADD AX, 64
    CALL probability
    JL contour
    JMP paint
contour:
    MOV AX, 0xb6
    MOV [ink], AX
paint:
    MOV AX, [cursor]
    ADD AX, 0x1100
    PUSH AX
    POP BX
    LDBA
    CMP AX, 0
    JE store
    MOV AX, 0xf4
    MOV [ink], AX
store:
    MOV AX, [cursor]
    ADD AX, 0x4000
    PUSH AX
    POP BX
    MOV AX, [ink]
    STBA
    MOV AX, [cursor]
    ADD AX, 1
    CMP AX, 0x7000
    JNE cell

slot:
    MOV [point], AX
    PUSH AX
    POP BX
    MOV AX, [BX+2]
    SHR AX, 8
    MOV [flags], AX
    AND AX, 1
    JE next_point

    ; Pack (y << 8) | (x << 2), then shift once to get y * 64 + x.
    MOV AX, [BX+0]
    MOV [packed], AX
    AND AX, 255
    MOV [column], AX
    SHL AX, 2
    MOV BX, packed
    STBA
    MOV AX, [packed]
    SHR AX, 2
    ADD AX, 0xa000
    MOV [center], AX

    MOV AX, [point]
    PUSH AX
    POP BX
    MOV AX, [flags]
    AND AX, 4
    JNE flipped
    MOV AX, [BX+2]
    AND AX, 1
    JNE class_one
    MOV AX, 0x9f
    JMP marker
class_one:
    MOV AX, 0xf7
    JMP marker
flipped:
    MOV AX, 0xf4
marker:
    MOV [ink], AX
    MOV AX, [flags]
    AND AX, 2
    JNE held_out
    MOV AX, [ink]
    MOV [axis_ink], AX
    MOV AX, 0x04
    MOV [diag_ink], AX
    JMP draw
held_out:
    MOV AX, [ink]
    MOV [diag_ink], AX
    MOV AX, 0x04
    MOV [axis_ink], AX
draw:
    MOV AX, [center]
    PUSH AX
    POP BX
    MOV AX, [ink]
    STBA
    MOV AX, [center]
    SUB AX, 64
    CALL axial
    MOV AX, [center]
    ADD AX, 64
    CALL axial

    MOV AX, [column]
    CMP AX, 0
    JE right_side
    MOV AX, [center]
    SUB AX, 1
    CALL axial
    MOV AX, [center]
    SUB AX, 65
    CALL diagonal
    MOV AX, [center]
    ADD AX, 63
    CALL diagonal
right_side:
    MOV AX, [column]
    CMP AX, 63
    JE next_point
    MOV AX, [center]
    ADD AX, 1
    CALL axial
    MOV AX, [center]
    SUB AX, 63
    CALL diagonal
    MOV AX, [center]
    ADD AX, 65
    CALL diagonal
next_point:
    MOV AX, [point]
    ADD AX, 4
    CMP AX, 0x7100
    JNE slot
    MOV AX, 0x0100
    INT 0x10
    HLT

probability:
    PUSH AX
    POP BX
    LDBA
    CMP AX, 128
    RET

axial:
    MOV DX, axis_ink
    JMP clipped_pixel
diagonal:
    MOV DX, diag_ink
clipped_pixel:
    CMP AX, 0xa000
    JL outside
    CMP AX, 0xb000
    JL inside
outside:
    RET
inside:
    PUSH AX
    PUSH DX
    POP BX
    LDBA
    POP BX
    STBA
    RET
