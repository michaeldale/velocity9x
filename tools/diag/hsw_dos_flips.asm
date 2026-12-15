; Full-screen DOS regression probe for the experimental mobile HD 4600 VxD.
; Build with NASM -f bin. Run in an already full-screen DOS box.
; Select another standard indexed mode with -DMODE=0x101, 0x105 or 0x107.
%ifndef MODE
%define MODE 0x103
%endif
bits 16
org 100h

    push cs
    pop es
    mov di, before
    call read_counts
    cmp word [before], 0d143h
    jne save_result                  ; driver absent: leave the current mode alone

    mov cx, MODE
    mov ax, 4f01h
    mov di, mode_info
    int 10h
    cmp ax, 004fh
    jne save_result
    mov al, [mode_info+1dh]
    xor ah, ah
    mov [additional_pages], ax
    mov si, [mode_info+14h]
    test si, si
    jz save_result
    mov [height], si
    inc ax
    cmp ax, 4                        ; this probe exercises the four target modes
    jb save_result
    cmp ax, 8
    ja save_result
    mov [pages], ax
    mul si
    test dx, dx
    jnz save_result
    cmp ax, 4096
    ja save_result
    mov [ring_lines], ax
    mov bx, MODE | 0x4000            ; request the linear framebuffer
    mov ax, 4f02h
    int 10h
    mov [mode_status], ax
    cmp ax, 004fh
    jne save_result

    xor si, si
    mov bp, 12
irregular_loop:
    xor si, 2                        ; alternate pages 2 and 0
    mov ax, si
    mul word [height]
    call set_origin
    dec bp
    jnz irregular_loop
    mov di, after_irregular
    call read_counts

    imul bp, [pages], 6
    xor si, si
sequential_loop:
    mov ax, si
    call set_origin
    add si, [height]
    cmp si, [ring_lines]
    jb next_request
    xor si, si
next_request:
    dec bp
    jnz sequential_loop
    mov di, after_sequential
    call read_counts

    mov ax, 3
    int 10h
save_result:
    push cs
    pop ds
    mov dx, filename
    xor cx, cx
    mov ah, 3ch
    int 21h
    jc io_error
    mov bx, ax
    mov dx, mode_status
    mov cx, result_end-mode_status
    mov ah, 40h
    int 21h
    jc io_error
    cmp ax, result_end-mode_status
    jne io_error
    mov ah, 3eh
    int 21h
    jc io_error
    mov ax, 4c00h
    int 21h
io_error:
    mov ax, 4c01h
    int 21h

; AX = Y origin in lines. Count BIOS errors for either request sequence.
set_origin:
    pushad
    mov dx, ax
    xor bx, bx
    xor cx, cx
    mov ax, 4f07h
    int 10h
    cmp ax, 004fh
    je flip_done
    inc word [flip_errors]
flip_done:
    popad
    ret

; DI = destination for a signature and three 32-bit cumulative counters.
read_counts:
    pushad
    mov ax, 0df43h
    mov bx, 742ah
    int 10h
    mov [di], ax
    mov [di+2], ecx
    mov [di+6], edx
    mov [di+10], ebx
    popad
    ret

filename db 'SEQCHK.BIN',0
pages dw 0
height dw 0
ring_lines dw 0
mode_status dw 0ffffh
flip_errors dw 0
additional_pages dw 0ffffh
before times 14 db 0
after_irregular times 14 db 0
after_sequential times 14 db 0
result_end:
mode_info times 256 db 0
