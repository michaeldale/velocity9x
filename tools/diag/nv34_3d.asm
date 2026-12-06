; NVIDIA GeForce FX 5200 (NV34) 3D engine probe VxD.
;
; Phases 1 and 2 of docs\plans\nvidia-nv34-3d.md. Loaded dynamically by
; V9XN343D.EXE, which decides every access; this VxD only executes an op
; list against the card and refuses anything outside it. The 2D write
; probe (nv34_2d.asm) is its source; what differs:
;
; It does no bring-up. The desktop driver's 2D engine owns channel 0
; (config B, docs\decisions\2026-12-06-nv34-config-b-and-full-bar1.md),
; so this probe writes into the driver's own push buffer at the PUT
; PFIFO shows, as the HAL and the 16-bit GDI arm do (eng_nv34.c,
; gdi_nv34.c): wait for idle, write at PUT, wrap with a jump to 0 when
; the words do not fit, kick, wait for idle again. An op list runs at
; ring 0 without yielding, so neither of those writers can interleave.
;
; It finds PCI 10DE:0322 with configuration mechanism 1, maps BAR0 (16 MiB
; of registers, which hold PRAMIN at 700000h), a 256 KiB scratch window
; of video memory at BAR1 + 800000h and the driver's 32 KiB push buffer at
; BAR1 + 7EF0000h (nv34_hw16.c's reserve), and runs:
;
;   MMIO read32    - the units N34MM.VXD reads (nv34_mmio_probe.asm), the
;                    PGRAPH trap and debug registers, the RDI port, and
;                    channel 0's DMA PUT and GET (USER + 40h, 44h).
;   MMIO write32   - interrupt acknowledges, the RDI port, and the PGRAPH
;                    registers nouveau's nv30_gr_init writes with values
;                    other than xf86-video-nv's (the exe decides whether).
;                    No PFIFO setup, CRTC, PRAMDAC or PLL register.
;   PRAMIN ops     - write, read, fill, read block inside instance memory
;                    10000h-17FFFh (BAR0 + 710000h): RAMHT slots, the 3D
;                    and DMA objects, and a PGRAPH context image at 13000h.
;                    The bring-up's tables end at 1209Fh; the rest of
;                    instance memory is never written by the driver.
;   VRAM ops       - write, read, fill, pattern, read block inside the
;                    scratch window.
;   channel ops    - begin at PUT, write a word, kick (above).
;   wait           - an MMIO dword under a mask equal to a value, at most
;                    N343_WAIT_LIMIT reads.
;   save/restore   - the scratch window to and from a copy here.
;
; The scratch window is video memory 8 MiB in, above any desktop the
; package sets (1280x1024x32 is 5 MiB); DirectDraw's heap may hold a
; surface there, which is why it is saved and restored inside one op
; list.

.386p

.xlist
include VMM.INC
include VWIN32.INC
.list

Declare_Virtual_Device N343D, 1, 0, N343_Control, \
                       Undefined_Device_ID, Undefined_Init_Order, , ,

N343_MAGIC              equ 44333433h ; "343D"
N343_DIOC_RUN           equ 1
N343_ID                 equ 032210deh ; device 0322h, vendor 10DEh
N343_OP_MAX             equ 2048
N343_BLOCK_DWORDS       equ 16384
N343_TIMEOUT            equ 0ffffffffh

N343_CFG_BAR0           equ 10h
N343_CFG_BAR1           equ 14h
N343_BAR_IO             equ 00000001h
N343_BASE_ALIGN         equ 00ffffffh
N343_MMIO_BYTES         equ 01000000h
N343_PRAMIN_OFFSET      equ 00710000h
N343_PRAMIN_BYTES       equ 00008000h
N343_SCRATCH_OFFSET     equ 00800000h
N343_SCRATCH_BYTES      equ 00040000h
N343_PUSH_OFFSET        equ 07ef0000h
N343_PUSH_BYTES         equ 00008000h

; Sharing channel 0 (nv34_2d.h): PFIFO's copy of DMA PUT and GET, equal
; once the pusher has caught up; PGRAPH STATUS 0 when the engine is idle;
; the channel's USER PUT; the eight zero dwords a wrap jumps back over.
N343_DMA_PUT            equ 003240h
N343_DMA_GET            equ 003244h
N343_PGRAPH_STATUS      equ 400700h
N343_PGRAPH_INTR        equ 400100h
N343_USER_PUT           equ 800040h
N343_PUSH_SKIP_BYTES    equ 32
N343_JUMP_0             equ 20000000h
N343_WRAPPED            equ 80000000h
N343_BOOT_CHIPSET_MASK  equ 1ff00000h
N343_BOOT_CHIPSET_NV34  equ 03400000h

; Op codes; the layout is four dwords: op, a, b, c.
N343_OP_MMIO_READ       equ 1   ; a offset
N343_OP_MMIO_WRITE      equ 2   ; a offset, b value
N343_OP_VRAM_WRITE      equ 3   ; a offset, b value
N343_OP_VRAM_READ       equ 4   ; a offset
N343_OP_VRAM_FILL       equ 5   ; a offset, b dwords, c value
N343_OP_VRAM_BLOCK      equ 6   ; a offset, b dwords -> block area
N343_OP_WAIT_MMIO       equ 7   ; a offset, b mask, c value
N343_OP_SAVE            equ 9
N343_OP_RESTORE         equ 10
N343_OP_VRAM_PATTERN    equ 11  ; a offset, b dwords, c seed
N343_OP_DELAY           equ 12  ; a PMC_BOOT_0 reads
N343_OP_PRAMIN_WRITE    equ 14  ; a offset, b value
N343_OP_PRAMIN_READ     equ 15  ; a offset
N343_OP_PRAMIN_FILL     equ 16  ; a offset, b dwords, c value
N343_OP_MMIO_COPY       equ 17  ; a source offset, b destination offset
N343_OP_MMIO_MODIFY     equ 18  ; a offset, b AND mask, c OR mask
N343_OP_PUSH_WRITE      equ 19  ; a offset, b value
N343_OP_PUSH_READ       equ 20  ; a offset
N343_OP_PUSH_FILL       equ 21  ; a offset, b dwords, c value
N343_OP_CHAN_BEGIN      equ 22  ; b dwords to come -> PUT used
N343_OP_CHAN_WORD       equ 23  ; a word
N343_OP_CHAN_KICK       equ 24  ; -> idle wait reads
N343_OP_PRAMIN_BLOCK    equ 25  ; a offset, b dwords -> block area
N343_DELAY_MAX          equ 100000
N343_WAIT_LIMIT         equ 2000000
N343_OP_BYTES           equ 16
N343_PATTERN_STEP       equ 9e3779b9h

; Status bits.
N343_ST_FOUND           equ 00000001h
N343_ST_MAPPED          equ 00000002h
N343_ST_IDENTITY        equ 00000004h
N343_ST_REFUSED         equ 00000008h
N343_ST_COMPLETE        equ 00000010h
N343_ST_BAD_BAR         equ 00000020h
N343_ST_TIMEOUT         equ 00000040h
N343_ST_SAVED           equ 00000080h

; Input: count, then count ops.
N343_IN_COUNT           equ 0
N343_IN_OPS             equ 4

; Output layout, in dwords. Must match struct v9x_n34wr_result in
; nv34_2d_win32.c.
N343_HEADER_DWORDS      equ 16
N343_RESULT_DWORDS      equ (N343_HEADER_DWORDS + N343_OP_MAX + N343_BLOCK_DWORDS)

VxD_LOCKED_DATA_SEG

; Reads accepted: start, limit (exclusive). N34MM.VXD's BAR0 list without
; PRAMIN (its own ops), plus the PGRAPH tile copies and USER PUT/GET.
N343ReadWindows label dword
    dd 000000h, 000008h ; PMC_BOOT_0, PMC_BOOT_1
    dd 000100h, 000104h ; PMC_INTR_0
    dd 000140h, 000144h ; PMC_INTR_EN_0
    dd 000200h, 000204h ; PMC_ENABLE
    dd 001100h, 001104h ; PBUS_INTR_0
    dd 002080h, 002084h ; PFIFO_DEBUG_0
    dd 002100h, 002104h ; PFIFO_INTR_0
    dd 002140h, 002144h ; PFIFO_INTR_EN_0
    dd 002200h, 002224h ; PFIFO config, RAMHT, RAMFC, RAMRO
    dd 002400h, 002404h ; PFIFO runout status
    dd 002500h, 002510h ; PFIFO_CACHES, MODE, DMA, SIZE
    dd 003000h, 003004h ; CACHE0_PUSH0
    dd 003040h, 003058h ; CACHE0_PULL0, PULL1
    dd 003200h, 003214h ; CACHE1_PUSH0, PUSH1, PUT
    dd 003220h, 003234h ; CACHE1 DMA push, fetch, state, instance, ctl
    dd 003240h, 00325ch ; CACHE1 DMA put, get, ref, subroutine, pull, hash
    dd 003270h, 003284h ; CACHE1_GET, CACHE1_ENGINE
    dd 0032a0h, 0032a4h ; CACHE1_DMA_DCOUNT
    dd 009100h, 009104h ; PTIMER_INTR_0
    dd 009140h, 009144h ; PTIMER_INTR_EN_0
    dd 009200h, 009214h ; PTIMER numerator, denominator
    dd 009400h, 009414h ; PTIMER time
    dd 100000h, 100004h ; PFB_BOOT_0
    dd 100200h, 100210h ; PFB_CONFIG_0, CONFIG_1, 208h, FIFO_DATA
    dd 100240h, 1002c0h ; PFB tile regions 0-7
    dd 101000h, 101004h ; PEXTDEV straps
    dd 400080h, 4000c4h ; PGRAPH_DEBUG_0 .. 4, 98h-C0h (nv30_gr_init)
    dd 400100h, 40010ch ; PGRAPH_INTR, NSTATUS, NSOURCE
    dd 400140h, 40014ch ; PGRAPH_INTR_EN, CTX_CONTROL, CTX_USER
    dd 400610h, 400614h ; PGRAPH LIMIT_VIOL_PIX
    dd 400640h, 40069ch ; PGRAPH BOFFSET, BBASE, BPITCH, BLIMIT
    dd 400700h, 400760h ; PGRAPH STATUS, TRAPPED_ADDR/DATA .. RDI, 75Ch
    dd 400780h, 40078ch ; PGRAPH channel context table, pointer, xfer
    dd 400890h, 400894h ; PGRAPH 890h (nv30_gr_init)
    dd 4008a4h, 4008ach ; PGRAPH 8A4h, 8A8h (nv30_gr_init)
    dd 400b80h, 400b8ch ; PGRAPH B80h-B88h (nv30_gr_init)
    dd 400ba0h, 400ba8h ; PGRAPH BA0h, BA4h (nv30_gr_init)
    dd 400900h, 400980h ; PGRAPH tile copy 0 (NVLoadStateExt)
    dd 4009a4h, 4009ach ; PGRAPH PFB_CONFIG copy
    dd 406900h, 406980h ; PGRAPH tile copy 1
    dd 600800h, 600804h ; PCRTC_START
    dd 800040h, 800048h ; USER channel 0 DMA PUT, GET
N343_READ_WINDOW_COUNT  equ ($ - N343ReadWindows) / 8

; Writes accepted: exact offsets. The channel's PUT; the interrupt
; acknowledges and PGRAPH's FIFO access bit a trap leaves off (nouveau
; nv10_gr_intr); the RDI port; and the PGRAPH registers nouveau's
; nv30_gr_init (gr\nv30.c) writes, for the run that tries its values.
N343WriteOffsets label dword
    dd 800040h          ; USER channel 0 DMA PUT
    dd 002100h          ; PFIFO_INTR_0 acknowledge
    dd 400100h          ; PGRAPH_INTR acknowledge
    dd 400720h          ; PGRAPH_FIFO access
    dd 400750h          ; PGRAPH RDI index
    dd 400754h          ; PGRAPH RDI data
    dd 400084h          ; PGRAPH_DEBUG_1
    dd 40008ch          ; PGRAPH_DEBUG_3
    dd 400090h          ; PGRAPH_DEBUG_4
    dd 400098h          ; PGRAPH 98h
    dd 40009ch          ; PGRAPH 9Ch
    dd 4000a0h          ; PGRAPH A0h
    dd 4000a4h          ; PGRAPH A4h
    dd 4000c0h          ; PGRAPH C0h
    dd 400610h          ; PGRAPH LIMIT_VIOL_PIX
    dd 400890h          ; PGRAPH 890h
    dd 4008a4h          ; PGRAPH 8A4h
    dd 4008a8h          ; PGRAPH 8A8h
    dd 400b80h          ; PGRAPH B80h
    dd 400b84h          ; PGRAPH B84h
    dd 400b88h          ; PGRAPH B88h
    dd 400ba0h          ; PGRAPH BA0h
    dd 400ba4h          ; PGRAPH BA4h
    dd 400784h          ; PGRAPH CHANNEL_CTX_POINTER (nv20_gr_chan_fini)
    dd 400788h          ; PGRAPH CHANNEL_CTX_XFER, 1 load, 2 save
N343_WRITE_OFFSET_COUNT equ ($ - N343WriteOffsets) / 4

; Write ranges accepted: start, limit (exclusive). None; the one empty
; entry keeps the search loop's count above zero.
N343WriteRanges label dword
    dd 000000h, 000000h
N343_WRITE_RANGE_COUNT  equ ($ - N343WriteRanges) / 8

N343Result label dword
    dd N343_MAGIC               ; 00 magic
    dd 0                        ; 01 status
    dd 0                        ; 02 id dword
    dd 0                        ; 03 BAR0
    dd 0                        ; 04 BAR1
    dd 0                        ; 05 PMC_BOOT_0
    dd 0                        ; 06 reserved
    dd 0                        ; 07 reserved
    dd 0                        ; 08 ops executed
    dd 0                        ; 09 index of the refused op
    dd 0                        ; 10 block dwords used
    dd 0                        ; 11 configuration address
    dd 0                        ; 12 reserved
    dd 0                        ; 13 reserved
    dd 0                        ; 14 reserved
    dd 0                        ; 15 reserved
N343OpResults dd N343_OP_MAX dup (0)
N343Block     dd N343_BLOCK_DWORDS dup (0)
N343Saved     dd (N343_SCRATCH_BYTES / 4) dup (0)
N343Mmio      dd 0
N343Scratch   dd 0
N343Push      dd 0
N343Config    dd 0
; The channel write position (bytes into the push buffer), and 1 between
; a begin and its kick, 2 when the begin found the engine held and the
; batch is being skipped.
N343Cursor    dd 0
N343Open      dd 0
VxD_LOCKED_DATA_ENDS

VxD_LOCKED_CODE_SEG

; EAX = PCI configuration address. Returns EAX = configuration dword.
; 0CF8h saved and restored with interrupts off.
BeginProc N343_Pci_Read
    push    ebx
    push    ecx
    push    edx
    pushfd
    cli
    mov     ebx, eax
    mov     dx, 0cf8h
    in      eax, dx
    mov     ecx, eax
    mov     eax, ebx
    out     dx, eax
    mov     dx, 0cfch
    in      eax, dx
    mov     ebx, eax
    mov     dx, 0cf8h
    mov     eax, ecx
    out     dx, eax
    mov     eax, ebx
    popfd
    pop     edx
    pop     ecx
    pop     ebx
    ret
EndProc N343_Pci_Read

; Scans buses 0-15, device slots 0-31, function 0, for 10DE:0322.
; Returns CF clear and EAX = configuration address, or CF set.
BeginProc N343_Find
    push    ebx
    mov     ebx, 80000000h
N343_Find_Next:
    mov     eax, ebx
    call    N343_Pci_Read
    cmp     eax, N343_ID
    je      short N343_Find_Found
    add     ebx, 800h
    cmp     ebx, 80100000h
    jb      short N343_Find_Next
    pop     ebx
    stc
    ret
N343_Find_Found:
    mov     N343Result[8], eax
    mov     eax, ebx
    pop     ebx
    clc
    ret
EndProc N343_Find

; EAX = BAR as read. Returns CF clear and EAX = base if it is a 16 MiB-
; aligned, non-zero memory BAR.
BeginProc N343_Memory_Base
    test    eax, N343_BAR_IO
    jnz     short N343_Memory_Base_Bad
    and     eax, NOT 0fh
    jz      short N343_Memory_Base_Bad
    test    eax, N343_BASE_ALIGN
    jnz     short N343_Memory_Base_Bad
    clc
    ret
N343_Memory_Base_Bad:
    stc
    ret
EndProc N343_Memory_Base

; Finds and maps the card once. Returns CF clear when all three windows are
; mapped and the identity check passed.
BeginProc N343_Map
    pushad
    cmp     N343Push, 0
    jne     N343_Map_Ok

    call    N343_Find
    jc      N343_Map_Fail
    mov     N343Config, eax
    mov     N343Result[44], eax
    or      N343Result[4], N343_ST_FOUND

    mov     eax, N343Config
    or      eax, N343_CFG_BAR1
    call    N343_Pci_Read
    mov     N343Result[16], eax
    call    N343_Memory_Base
    jc      N343_Map_Bad_Bar
    mov     edi, eax

    mov     eax, N343Config
    or      eax, N343_CFG_BAR0
    call    N343_Pci_Read
    mov     N343Result[12], eax
    call    N343_Memory_Base
    jc      N343_Map_Bad_Bar

    VMMcall _MapPhysToLinear,<eax,N343_MMIO_BYTES,0>
    cmp     eax, 0ffffffffh
    je      N343_Map_Fail
    mov     N343Mmio, eax

    ; PMC_BOOT_0 names chipset 34h (nouveau base.c; measured 034200B1 on
    ; M-28DFMK), or no window of video memory is mapped.
    mov     edx, [eax]
    mov     N343Result[20], edx
    and     edx, N343_BOOT_CHIPSET_MASK
    cmp     edx, N343_BOOT_CHIPSET_NV34
    jne     N343_Map_Fail
    or      N343Result[4], N343_ST_IDENTITY

    mov     eax, edi
    add     eax, N343_SCRATCH_OFFSET
    VMMcall _MapPhysToLinear,<eax,N343_SCRATCH_BYTES,0>
    cmp     eax, 0ffffffffh
    je      N343_Map_Fail
    mov     N343Scratch, eax

    mov     eax, edi
    add     eax, N343_PUSH_OFFSET
    VMMcall _MapPhysToLinear,<eax,N343_PUSH_BYTES,0>
    cmp     eax, 0ffffffffh
    je      N343_Map_Fail
    mov     N343Push, eax
    or      N343Result[4], N343_ST_MAPPED

N343_Map_Ok:
    popad
    clc
    ret
N343_Map_Bad_Bar:
    or      N343Result[4], N343_ST_BAD_BAR
N343_Map_Fail:
    popad
    stc
    ret
EndProc N343_Map

; EDX = offset. CF clear if readable.
BeginProc N343_Read_Allowed
    push    ecx
    push    esi
    test    edx, 3
    jnz     short N343_Read_Refused
    mov     esi, OFFSET32 N343ReadWindows
    mov     ecx, N343_READ_WINDOW_COUNT
N343_Read_Next:
    cmp     edx, [esi]
    jb      short N343_Read_Skip
    cmp     edx, [esi+4]
    jb      short N343_Read_Accepted
N343_Read_Skip:
    add     esi, 8
    dec     ecx
    jnz     short N343_Read_Next
N343_Read_Refused:
    pop     esi
    pop     ecx
    stc
    ret
N343_Read_Accepted:
    pop     esi
    pop     ecx
    clc
    ret
EndProc N343_Read_Allowed

; EDX = offset. CF clear if writable: an exact offset from
; N343WriteOffsets or one inside N343WriteRanges.
BeginProc N343_Write_Allowed
    push    ecx
    push    esi
    test    edx, 3
    jnz     short N343_Write_Refused
    mov     esi, OFFSET32 N343WriteOffsets
    mov     ecx, N343_WRITE_OFFSET_COUNT
N343_Write_Next:
    cmp     edx, [esi]
    je      short N343_Write_Accepted
    add     esi, 4
    dec     ecx
    jnz     short N343_Write_Next
    mov     esi, OFFSET32 N343WriteRanges
    mov     ecx, N343_WRITE_RANGE_COUNT
N343_Write_Range_Next:
    cmp     edx, [esi]
    jb      short N343_Write_Range_Skip
    cmp     edx, [esi+4]
    jb      short N343_Write_Accepted
N343_Write_Range_Skip:
    add     esi, 8
    dec     ecx
    jnz     short N343_Write_Range_Next
N343_Write_Refused:
    pop     esi
    pop     ecx
    stc
    ret
N343_Write_Accepted:
    pop     esi
    pop     ecx
    clc
    ret
EndProc N343_Write_Allowed

; EDX = offset, ECX = dwords (at least 1), EAX = window bytes. CF clear if
; the run lies inside the window and is aligned.
BeginProc N343_Window_Allowed
    push    ebx
    test    edx, 3
    jnz     short N343_Window_Refused
    test    ecx, ecx
    jz      short N343_Window_Refused
    cmp     edx, eax
    jae     short N343_Window_Refused
    mov     ebx, ecx
    shr     ebx, 30
    jnz     short N343_Window_Refused
    mov     ebx, ecx
    shl     ebx, 2
    add     ebx, edx
    cmp     ebx, eax
    ja      short N343_Window_Refused
    pop     ebx
    clc
    ret
N343_Window_Refused:
    pop     ebx
    stc
    ret
EndProc N343_Window_Allowed

; ESI = op (four dwords), EBX = the window's linear base, EAX = its bytes.
; The write, read and fill shapes every window op shares. Returns EAX = the
; op's result, CF set if refused.
BeginProc N343_Window_Op
    push    ecx
    push    edx
    push    edi
    mov     edx, [esi+4]
    mov     ecx, [esi]
    cmp     ecx, N343_OP_VRAM_WRITE
    je      short N343_Window_Write
    cmp     ecx, N343_OP_PRAMIN_WRITE
    je      short N343_Window_Write
    cmp     ecx, N343_OP_PUSH_WRITE
    je      short N343_Window_Write
    cmp     ecx, N343_OP_VRAM_READ
    je      short N343_Window_Read
    cmp     ecx, N343_OP_PRAMIN_READ
    je      short N343_Window_Read
    cmp     ecx, N343_OP_PUSH_READ
    je      short N343_Window_Read

    ; A fill: b dwords of c.
    mov     ecx, [esi+8]
    call    N343_Window_Allowed
    jc      short N343_Window_Op_Refused
    lea     edi, [ebx+edx]
    mov     eax, [esi+12]
    cld
    rep     stosd
    xor     eax, eax
    jmp     short N343_Window_Op_Done

N343_Window_Write:
    mov     ecx, 1
    call    N343_Window_Allowed
    jc      short N343_Window_Op_Refused
    mov     eax, [esi+8]
    mov     [ebx+edx], eax
    xor     eax, eax
    jmp     short N343_Window_Op_Done

N343_Window_Read:
    mov     ecx, 1
    call    N343_Window_Allowed
    jc      short N343_Window_Op_Refused
    mov     eax, [ebx+edx]

N343_Window_Op_Done:
    pop     edi
    pop     edx
    pop     ecx
    clc
    ret
N343_Window_Op_Refused:
    pop     edi
    pop     edx
    pop     ecx
    stc
    ret
EndProc N343_Window_Op

; Waits until the pusher has caught up (PFIFO's GET equals its PUT) and
; PGRAPH STATUS reads 0, at most N343_WAIT_LIMIT tries. Returns CF clear
; and ECX = the tries taken, or CF set.
BeginProc N343_Wait_Idle
    push    eax
    push    ebx
    mov     ebx, N343Mmio
    xor     ecx, ecx
N343_Wait_Idle_Next:
    mov     eax, [ebx+N343_DMA_GET]
    cmp     eax, [ebx+N343_DMA_PUT]
    jne     short N343_Wait_Idle_Busy
    mov     eax, [ebx+N343_PGRAPH_STATUS]
    test    eax, eax
    jnz     short N343_Wait_Idle_Busy
    ; A trap holds the engine with STATUS 0 and GET at PUT (the methods
    ; wait in CACHE1), so a pending interrupt is not idle either.
    mov     eax, [ebx+N343_PGRAPH_INTR]
    test    eax, eax
    jz      short N343_Wait_Idle_Done
N343_Wait_Idle_Busy:
    inc     ecx
    cmp     ecx, N343_WAIT_LIMIT
    jb      short N343_Wait_Idle_Next
    pop     ebx
    pop     eax
    stc
    ret
N343_Wait_Idle_Done:
    pop     ebx
    pop     eax
    clc
    ret
EndProc N343_Wait_Idle

; ESI = op (four dwords). Returns EAX = the op's result, CF set if refused.
BeginProc N343_Execute
    push    ebx
    push    ecx
    push    edx
    push    edi
    mov     eax, [esi]
    mov     edx, [esi+4]

    cmp     eax, N343_OP_MMIO_READ
    jne     short N343_Exec_Not_Read
    call    N343_Read_Allowed
    jc      N343_Exec_Refused
    mov     ebx, N343Mmio
    mov     eax, [ebx+edx]
    jmp     N343_Exec_Done
N343_Exec_Not_Read:

    cmp     eax, N343_OP_MMIO_WRITE
    jne     short N343_Exec_Not_Write
    call    N343_Write_Allowed
    jc      N343_Exec_Refused
    mov     ebx, N343Mmio
    mov     eax, [esi+8]
    mov     [ebx+edx], eax
    xor     eax, eax
    jmp     N343_Exec_Done
N343_Exec_Not_Write:

    ; The value copied is the op's result.
    cmp     eax, N343_OP_MMIO_COPY
    jne     short N343_Exec_Not_Copy
    call    N343_Read_Allowed
    jc      N343_Exec_Refused
    mov     edi, edx
    mov     edx, [esi+8]
    call    N343_Write_Allowed
    jc      N343_Exec_Refused
    mov     ebx, N343Mmio
    mov     eax, [ebx+edi]
    mov     [ebx+edx], eax
    jmp     N343_Exec_Done
N343_Exec_Not_Copy:

    ; The value written is the op's result.
    cmp     eax, N343_OP_MMIO_MODIFY
    jne     short N343_Exec_Not_Modify
    call    N343_Write_Allowed
    jc      N343_Exec_Refused
    call    N343_Read_Allowed
    jc      N343_Exec_Refused
    mov     ebx, N343Mmio
    mov     eax, [ebx+edx]
    and     eax, [esi+8]
    or      eax, [esi+12]
    mov     [ebx+edx], eax
    jmp     N343_Exec_Done
N343_Exec_Not_Modify:

    cmp     eax, N343_OP_VRAM_WRITE
    je      short N343_Exec_Vram
    cmp     eax, N343_OP_VRAM_READ
    je      short N343_Exec_Vram
    cmp     eax, N343_OP_VRAM_FILL
    jne     short N343_Exec_Not_Vram
N343_Exec_Vram:
    mov     ebx, N343Scratch
    mov     eax, N343_SCRATCH_BYTES
    call    N343_Window_Op
    jc      N343_Exec_Refused
    jmp     N343_Exec_Done
N343_Exec_Not_Vram:

    cmp     eax, N343_OP_PRAMIN_WRITE
    je      short N343_Exec_Pramin
    cmp     eax, N343_OP_PRAMIN_READ
    je      short N343_Exec_Pramin
    cmp     eax, N343_OP_PRAMIN_FILL
    jne     short N343_Exec_Not_Pramin
N343_Exec_Pramin:
    mov     ebx, N343Mmio
    add     ebx, N343_PRAMIN_OFFSET
    mov     eax, N343_PRAMIN_BYTES
    call    N343_Window_Op
    jc      N343_Exec_Refused
    jmp     N343_Exec_Done
N343_Exec_Not_Pramin:

    cmp     eax, N343_OP_PUSH_WRITE
    je      short N343_Exec_Push
    cmp     eax, N343_OP_PUSH_READ
    je      short N343_Exec_Push
    cmp     eax, N343_OP_PUSH_FILL
    jne     short N343_Exec_Not_Push
N343_Exec_Push:
    mov     ebx, N343Push
    mov     eax, N343_PUSH_BYTES
    call    N343_Window_Op
    jc      N343_Exec_Refused
    jmp     N343_Exec_Done
N343_Exec_Not_Push:

    cmp     eax, N343_OP_VRAM_PATTERN
    jne     short N343_Exec_Not_Pattern
    mov     ecx, [esi+8]
    mov     eax, N343_SCRATCH_BYTES
    call    N343_Window_Allowed
    jc      N343_Exec_Refused
    mov     edi, N343Scratch
    add     edi, edx
    mov     eax, [esi+12]
N343_Exec_Pattern_Next:
    mov     [edi], eax
    add     eax, N343_PATTERN_STEP
    add     edi, 4
    dec     ecx
    jnz     short N343_Exec_Pattern_Next
    xor     eax, eax
    jmp     N343_Exec_Done
N343_Exec_Not_Pattern:

    ; A block read from the scratch window or from instance memory.
    cmp     eax, N343_OP_VRAM_BLOCK
    je      short N343_Exec_Block
    cmp     eax, N343_OP_PRAMIN_BLOCK
    jne     N343_Exec_Not_Block
    mov     ecx, [esi+8]
    mov     eax, N343_PRAMIN_BYTES
    call    N343_Window_Allowed
    jc      N343_Exec_Refused
    mov     ebx, N343Mmio
    add     ebx, N343_PRAMIN_OFFSET
    jmp     short N343_Exec_Block_Copy
N343_Exec_Block:
    mov     ecx, [esi+8]
    mov     eax, N343_SCRATCH_BYTES
    call    N343_Window_Allowed
    jc      N343_Exec_Refused
    mov     ebx, N343Scratch
N343_Exec_Block_Copy:
    mov     eax, N343Result[40]
    mov     edi, eax
    add     edi, ecx
    cmp     edi, N343_BLOCK_DWORDS
    ja      N343_Exec_Refused
    mov     N343Result[40], edi
    push    esi
    mov     esi, ebx
    add     esi, edx
    lea     edi, N343Block[eax*4]
    cld
    rep     movsd
    pop     esi
    jmp     N343_Exec_Done
N343_Exec_Not_Block:

    ; Returns the reads taken, or N343_TIMEOUT.
    cmp     eax, N343_OP_WAIT_MMIO
    jne     short N343_Exec_Not_Wait_Mmio
    call    N343_Read_Allowed
    jc      N343_Exec_Refused
    mov     ebx, N343Mmio
    add     ebx, edx
    xor     eax, eax
N343_Exec_Wait_Mmio_Next:
    mov     ecx, [ebx]
    and     ecx, [esi+8]
    cmp     ecx, [esi+12]
    je      N343_Exec_Done
    inc     eax
    cmp     eax, N343_WAIT_LIMIT
    jb      short N343_Exec_Wait_Mmio_Next
    or      N343Result[4], N343_ST_TIMEOUT
    mov     eax, N343_TIMEOUT
    jmp     N343_Exec_Done
N343_Exec_Not_Wait_Mmio:

    ; Waits for idle, takes PUT from PFIFO and makes room for b dwords,
    ; wrapping to just past the skips with a jump word when they would
    ; not fit before the buffer's end (less one dword kept for that jump).
    ; Returns the byte position, with N343_WRAPPED set if it wrapped.
    cmp     eax, N343_OP_CHAN_BEGIN
    jne     N343_Exec_Not_Begin
    cmp     N343Open, 0
    jne     N343_Exec_Refused
    mov     ecx, [esi+8]
    cmp     ecx, N343_PUSH_BYTES / 4 - 16
    ja      N343_Exec_Refused
    ; N343_Wait_Idle returns its tries in ECX: the size is read again
    ; after it (the first build skipped the wrap at the buffer's end).
    call    N343_Wait_Idle
    mov     ecx, [esi+8]
    jnc     short N343_Exec_Begin_Idle
    ; Not idle (a trap holds the engine): the batch is skipped, its words
    ; and kick pass without writing, and the rest of the list - the
    ; acknowledges, the cleanup, the restore - still runs.
    mov     N343Open, 2
    jmp     N343_Exec_Timeout
N343_Exec_Begin_Idle:
    mov     ebx, N343Mmio
    mov     eax, [ebx+N343_DMA_PUT]
    test    eax, 3
    jnz     N343_Exec_Refused
    cmp     eax, N343_PUSH_BYTES
    jae     N343_Exec_Refused
    cmp     eax, N343_PUSH_SKIP_BYTES
    jb      N343_Exec_Refused
    mov     edx, ecx
    shl     edx, 2
    add     edx, eax
    add     edx, 4
    cmp     edx, N343_PUSH_BYTES
    jbe     short N343_Exec_Begin_Fits
    mov     edi, N343Push
    mov     dword ptr [edi+eax], N343_JUMP_0
    mov     N343Cursor, N343_PUSH_SKIP_BYTES
    mov     N343Open, 1
    mov     eax, N343_PUSH_SKIP_BYTES OR N343_WRAPPED
    jmp     N343_Exec_Done
N343_Exec_Begin_Fits:
    mov     N343Cursor, eax
    mov     N343Open, 1
    jmp     N343_Exec_Done
N343_Exec_Not_Begin:

    ; One word at the cursor; the last dword of the buffer stays free.
    cmp     eax, N343_OP_CHAN_WORD
    jne     short N343_Exec_Not_Word
    xor     eax, eax
    cmp     N343Open, 2
    je      N343_Exec_Done
    cmp     N343Open, 1
    jne     N343_Exec_Refused
    mov     eax, N343Cursor
    mov     ecx, eax
    add     ecx, 8
    cmp     ecx, N343_PUSH_BYTES
    ja      N343_Exec_Refused
    mov     edi, N343Push
    mov     [edi+eax], edx
    add     eax, 4
    mov     N343Cursor, eax
    xor     eax, eax
    jmp     N343_Exec_Done
N343_Exec_Not_Word:

    ; Writes PUT, waits for PFIFO to show it, then for idle. Returns the
    ; idle wait's reads, or N343_TIMEOUT (a trap stops the engine short
    ; of idle; the exe reads the trap registers after).
    cmp     eax, N343_OP_CHAN_KICK
    jne     short N343_Exec_Not_Kick
    cmp     N343Open, 2
    jne     short N343_Exec_Kick_Open
    mov     N343Open, 0
    jmp     N343_Exec_Timeout
N343_Exec_Kick_Open:
    cmp     N343Open, 1
    jne     N343_Exec_Refused
    mov     N343Open, 0
    mov     ebx, N343Mmio
    mov     eax, N343Cursor
    mov     [ebx+N343_USER_PUT], eax
    xor     ecx, ecx
N343_Exec_Kick_Seen:
    cmp     eax, [ebx+N343_DMA_PUT]
    je      short N343_Exec_Kick_Idle
    inc     ecx
    cmp     ecx, N343_WAIT_LIMIT
    jb      short N343_Exec_Kick_Seen
    jmp     N343_Exec_Timeout
N343_Exec_Kick_Idle:
    call    N343_Wait_Idle
    jc      N343_Exec_Timeout
    mov     eax, ecx
    jmp     N343_Exec_Done
N343_Exec_Not_Kick:

    cmp     eax, N343_OP_DELAY
    jne     short N343_Exec_Not_Delay
    mov     ecx, edx
    test    ecx, ecx
    jz      N343_Exec_Refused
    cmp     ecx, N343_DELAY_MAX
    ja      N343_Exec_Refused
    mov     ebx, N343Mmio
N343_Exec_Delay_Next:
    mov     eax, [ebx]
    dec     ecx
    jnz     short N343_Exec_Delay_Next
    jmp     N343_Exec_Done
N343_Exec_Not_Delay:

    cmp     eax, N343_OP_SAVE
    jne     short N343_Exec_Not_Save
    push    esi
    mov     esi, N343Scratch
    mov     edi, OFFSET32 N343Saved
    mov     ecx, N343_SCRATCH_BYTES / 4
    cld
    rep     movsd
    pop     esi
    or      N343Result[4], N343_ST_SAVED
    xor     eax, eax
    jmp     short N343_Exec_Done
N343_Exec_Not_Save:

    cmp     eax, N343_OP_RESTORE
    jne     short N343_Exec_Refused
    ; Only what was saved in this run goes back.
    test    N343Result[4], N343_ST_SAVED
    jz      short N343_Exec_Refused
    push    esi
    mov     esi, OFFSET32 N343Saved
    mov     edi, N343Scratch
    mov     ecx, N343_SCRATCH_BYTES / 4
    cld
    rep     movsd
    pop     esi
    xor     eax, eax
    jmp     short N343_Exec_Done

N343_Exec_Timeout:
    or      N343Result[4], N343_ST_TIMEOUT
    mov     eax, N343_TIMEOUT

N343_Exec_Done:
    pop     edi
    pop     edx
    pop     ecx
    pop     ebx
    clc
    ret
N343_Exec_Refused:
    pop     edi
    pop     edx
    pop     ecx
    pop     ebx
    stc
    ret
EndProc N343_Execute

; EBP = DIOC input buffer, ECX = its byte count.
BeginProc N343_Run
    pushad
    mov     eax, [ebp+N343_IN_COUNT]
    cmp     eax, N343_OP_MAX
    ja      short N343_Run_Refused
    sub     ecx, N343_IN_OPS
    shr     ecx, 4
    cmp     eax, ecx
    ja      short N343_Run_Refused
    call    N343_Map
    jc      short N343_Run_Done

    mov     ecx, [ebp+N343_IN_COUNT]
    lea     esi, [ebp+N343_IN_OPS]
    mov     edi, OFFSET32 N343OpResults
    xor     ebx, ebx
    jecxz   short N343_Run_Complete
N343_Run_Next:
    call    N343_Execute
    jc      short N343_Run_Refused_At
    mov     [edi], eax
    inc     ebx
    mov     N343Result[32], ebx
    add     esi, N343_OP_BYTES
    add     edi, 4
    dec     ecx
    jnz     short N343_Run_Next
N343_Run_Complete:
    or      N343Result[4], N343_ST_COMPLETE
    jmp     short N343_Run_Done
N343_Run_Refused_At:
    mov     N343Result[36], ebx
N343_Run_Refused:
    or      N343Result[4], N343_ST_REFUSED
N343_Run_Done:
    popad
    ret
EndProc N343_Run

BeginProc N343_Reset_Result
    pushad
    mov     edi, OFFSET32 N343Result + 4
    mov     ecx, N343_RESULT_DWORDS - 1
    xor     eax, eax
    cld
    rep     stosd
    popad
    ret
EndProc N343_Reset_Result

BeginProc N343_W32_DeviceIoControl
    cmp     ecx, DIOC_OPEN
    je      N343_Dioc_Ok
    cmp     ecx, DIOC_CLOSEHANDLE
    je      N343_Dioc_Ok
    cmp     ecx, N343_DIOC_RUN
    jne     N343_Dioc_Fail

    pushad
    mov     ebx, esi
    mov     ebp, [ebx.lpvInBuffer]
    test    ebp, ebp
    jz      N343_Dioc_Copy_Fail
    mov     ecx, [ebx.cbInBuffer]
    cmp     ecx, N343_IN_OPS
    jb      N343_Dioc_Copy_Fail
    mov     edi, [ebx.lpvOutBuffer]
    test    edi, edi
    jz      N343_Dioc_Copy_Fail
    cmp     [ebx.cbOutBuffer], N343_RESULT_DWORDS * 4
    jb      N343_Dioc_Copy_Fail

    call    N343_Reset_Result
    mov     ecx, [ebx.cbInBuffer]
    call    N343_Run

    mov     edi, [ebx.lpvOutBuffer]
    mov     esi, OFFSET32 N343Result
    mov     ecx, N343_RESULT_DWORDS
    cld
    rep     movsd
    mov     eax, [ebx.lpcbBytesReturned]
    test    eax, eax
    jz      short N343_Dioc_Copy_Done
    mov     dword ptr [eax], N343_RESULT_DWORDS * 4
N343_Dioc_Copy_Done:
    popad
N343_Dioc_Ok:
    xor     eax, eax
    ret

N343_Dioc_Copy_Fail:
    popad
N343_Dioc_Fail:
    mov     eax, 1
    ret
EndProc N343_W32_DeviceIoControl

BeginProc N343_Dynamic_Init
    clc
    ret
EndProc N343_Dynamic_Init

BeginProc N343_Dynamic_Exit
    clc
    ret
EndProc N343_Dynamic_Exit

Begin_Control_Dispatch N343
    Control_Dispatch Sys_Dynamic_Device_Init, N343_Dynamic_Init
    Control_Dispatch Sys_Dynamic_Device_Exit, N343_Dynamic_Exit
    Control_Dispatch W32_DeviceIoControl, N343_W32_DeviceIoControl
End_Control_Dispatch N343

VxD_LOCKED_CODE_ENDS

end
