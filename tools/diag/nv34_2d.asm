; NVIDIA GeForce FX 5200 (NV34) 2D engine write probe VxD.
;
; Phase 4 of docs\plans\nvidia-nv34.md. Loaded dynamically by
; V9XN34WR.EXE, which decides every access; this VxD only executes an op
; list against the card and refuses anything outside it. The RIVA 128 write
; probe (nv3_2d.asm) is the model.
;
; It finds PCI 10DE:0322 with configuration mechanism 1, maps BAR0 (16 MiB
; of registers, which hold PRAMIN at 700000h), a 64 KiB scratch window of
; video memory at BAR1 + 800000h and the 32 KiB push buffer window at BAR1
; + 7FE0000h, and runs:
;
;   MMIO read32    - the units N34MM.VXD reads (nv34_mmio_probe.asm), the
;                    PGRAPH tile copies, and channel 0's DMA PUT and GET
;                    (USER + 40h, 44h).
;   MMIO write32   - exactly the registers xf86-video-nv's NVLoadStateExt
;                    writes before it draws, on an NV_ARCH_30 chip
;                    (nv_hw.c, commit 8234bcee, the engine half: PMC, the
;                    PFB tile regions, PGRAPH, PFIFO; not its PTIMER
;                    writes, see N34WWriteOffsets), and
;                    channel 0's DMA PUT. No CRTC, PRAMDAC or PLL register.
;   copy           - one MMIO dword read from a readable offset and written
;                    to a writable one (PGRAPH's copies of the PFB tile
;                    regions and PFB_CONFIG, as NVLoadStateExt does them).
;   read-modify    - one writable offset, ANDed and ORed (PGRAPH 710h).
;   PRAMIN ops     - write, read, fill inside instance memory 10000h-12FFFh
;                    (BAR0 + 710000h): xf86-video-nv's RAMHT, objects and
;                    the push buffer's DMA object.
;   push ops       - write, read, fill inside the push buffer window.
;   VRAM ops       - write, read, fill, pattern, read block inside the
;                    scratch window.
;   wait           - an MMIO dword under a mask equal to a value, at most
;                    N34W_WAIT_LIMIT reads.
;   save/restore   - the scratch window to and from a copy here.
;
; The scratch window is video memory 8 MiB in, above any desktop the
; package sets (1280x1024x32 is 5 MiB). The push buffer is where
; xf86-video-nv puts it on NV30: FbUsableSize, the top of a 128 MiB card
; less 128 KiB (nv_driver.c), 32 KiB long (its DMA object's limit 7FFFh).
; Nothing in the 16 MiB the desktop driver maps is touched but the scratch
; window, which is saved and restored.

.386p

.xlist
include VMM.INC
include VWIN32.INC
.list

Declare_Virtual_Device N34WR, 1, 0, N34W_Control, \
                       Undefined_Device_ID, Undefined_Init_Order, , ,

N34W_MAGIC              equ 52573433h ; "34WR"
N34W_DIOC_RUN           equ 1
N34W_ID                 equ 032210deh ; device 0322h, vendor 10DEh
N34W_OP_MAX             equ 768
N34W_BLOCK_DWORDS       equ 16384
N34W_TIMEOUT            equ 0ffffffffh

N34W_CFG_BAR0           equ 10h
N34W_CFG_BAR1           equ 14h
N34W_BAR_IO             equ 00000001h
N34W_BASE_ALIGN         equ 00ffffffh
N34W_MMIO_BYTES         equ 01000000h
N34W_PRAMIN_OFFSET      equ 00710000h
N34W_PRAMIN_BYTES       equ 00003000h
N34W_SCRATCH_OFFSET     equ 00800000h
N34W_SCRATCH_BYTES      equ 00010000h
N34W_PUSH_OFFSET        equ 07fe0000h
N34W_PUSH_BYTES         equ 00008000h
N34W_BOOT_CHIPSET_MASK  equ 1ff00000h
N34W_BOOT_CHIPSET_NV34  equ 03400000h

; Op codes; the layout is four dwords: op, a, b, c.
N34W_OP_MMIO_READ       equ 1   ; a offset
N34W_OP_MMIO_WRITE      equ 2   ; a offset, b value
N34W_OP_VRAM_WRITE      equ 3   ; a offset, b value
N34W_OP_VRAM_READ       equ 4   ; a offset
N34W_OP_VRAM_FILL       equ 5   ; a offset, b dwords, c value
N34W_OP_VRAM_BLOCK      equ 6   ; a offset, b dwords -> block area
N34W_OP_WAIT_MMIO       equ 7   ; a offset, b mask, c value
N34W_OP_SAVE            equ 9
N34W_OP_RESTORE         equ 10
N34W_OP_VRAM_PATTERN    equ 11  ; a offset, b dwords, c seed
N34W_OP_DELAY           equ 12  ; a PMC_BOOT_0 reads
N34W_OP_PRAMIN_WRITE    equ 14  ; a offset, b value
N34W_OP_PRAMIN_READ     equ 15  ; a offset
N34W_OP_PRAMIN_FILL     equ 16  ; a offset, b dwords, c value
N34W_OP_MMIO_COPY       equ 17  ; a source offset, b destination offset
N34W_OP_MMIO_MODIFY     equ 18  ; a offset, b AND mask, c OR mask
N34W_OP_PUSH_WRITE      equ 19  ; a offset, b value
N34W_OP_PUSH_READ       equ 20  ; a offset
N34W_OP_PUSH_FILL       equ 21  ; a offset, b dwords, c value
N34W_DELAY_MAX          equ 100000
N34W_WAIT_LIMIT         equ 2000000
N34W_OP_BYTES           equ 16
N34W_PATTERN_STEP       equ 9e3779b9h

; Status bits.
N34W_ST_FOUND           equ 00000001h
N34W_ST_MAPPED          equ 00000002h
N34W_ST_IDENTITY        equ 00000004h
N34W_ST_REFUSED         equ 00000008h
N34W_ST_COMPLETE        equ 00000010h
N34W_ST_BAD_BAR         equ 00000020h
N34W_ST_TIMEOUT         equ 00000040h
N34W_ST_SAVED           equ 00000080h

; Input: count, then count ops.
N34W_IN_COUNT           equ 0
N34W_IN_OPS             equ 4

; Output layout, in dwords. Must match struct v9x_n34wr_result in
; nv34_2d_win32.c.
N34W_HEADER_DWORDS      equ 16
N34W_RESULT_DWORDS      equ (N34W_HEADER_DWORDS + N34W_OP_MAX + N34W_BLOCK_DWORDS)

VxD_LOCKED_DATA_SEG

; Reads accepted: start, limit (exclusive). N34MM.VXD's BAR0 list without
; PRAMIN (its own ops), plus the PGRAPH tile copies and USER PUT/GET.
N34WReadWindows label dword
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
    dd 400080h, 400094h ; PGRAPH_DEBUG_0 .. 4
    dd 400100h, 40010ch ; PGRAPH_INTR, NSTATUS, NSOURCE
    dd 400140h, 40014ch ; PGRAPH_INTR_EN, CTX_CONTROL, CTX_USER
    dd 400640h, 40069ch ; PGRAPH BOFFSET, BBASE, BPITCH, BLIMIT
    dd 400700h, 400728h ; PGRAPH STATUS .. FIFO
    dd 400780h, 40078ch ; PGRAPH channel context table, pointer, xfer
    dd 400900h, 400980h ; PGRAPH tile copy 0 (NVLoadStateExt)
    dd 4009a4h, 4009ach ; PGRAPH PFB_CONFIG copy
    dd 406900h, 406980h ; PGRAPH tile copy 1
    dd 600800h, 600804h ; PCRTC_START
    dd 800040h, 800048h ; USER channel 0 DMA PUT, GET
N34W_READ_WINDOW_COUNT  equ ($ - N34WReadWindows) / 8

; Writes accepted: exact offsets, each one NVLoadStateExt writes on
; NV_ARCH_30 (nv_hw.c line numbers), or a range written by its loops.
N34WWriteOffsets label dword
    dd 000140h          ; PMC_INTR_EN_0                       945
    dd 000200h          ; PMC_ENABLE                          946-947
    ; No PTIMER: nv_hw.c 949-952 index a 32-bit pointer with byte offsets,
    ; so its writes land at 9800h, 9840h, 9500h and 9400h (TIME_0), not
    ; where the offsets suggest. 2D needs neither reading.
    dd 400080h          ; PGRAPH_DEBUG_0                      1166-1167
    dd 400140h          ; PGRAPH_INTR_EN                      1169
    dd 400100h          ; PGRAPH_INTR                         1170
    dd 400144h          ; PGRAPH_CTX_CONTROL                  1171
    dd 400714h          ; PGRAPH 714h                         1172
    dd 400720h          ; PGRAPH_FIFO                         1173
    dd 400710h          ; PGRAPH_SURFACE                      1174-1175
    dd 400084h          ; PGRAPH_DEBUG_1                      1265
    dd 400890h          ; PGRAPH 890h                         1266
    dd 40008ch          ; PGRAPH_DEBUG_3                      1267
    dd 400090h          ; PGRAPH_DEBUG_4                      1268
    dd 400610h          ; PGRAPH 610h                         1269
    dd 400b80h          ; PGRAPH B80h                         1270
    dd 400b88h          ; PGRAPH B88h                         1271
    dd 4009a4h, 4009a8h ; PGRAPH PFB_CONFIG copy              1362-1363
    dd 400750h          ; PGRAPH pipe address                 1364, 1366
    dd 400754h          ; PGRAPH pipe data                    1365, 1367
    dd 400820h, 400824h ; PGRAPH offset 0-1                   1369-1370
    dd 400864h, 400868h ; PGRAPH limit 0-1                    1371-1372
    dd 400b20h          ; PGRAPH B20h                         1375
    dd 400b04h          ; PGRAPH B04h                         1376
    dd 40053ch, 400540h ; PGRAPH clip 53Ch, 540h              1379-1380
    dd 400544h, 400548h ; PGRAPH clip 544h, 548h              1381-1382
    dd 002500h          ; PFIFO_CACHES          PFIFO[140h]   1384, 1419
    dd 002504h          ; PFIFO_MODE            PFIFO[141h]   1385
    dd 003200h          ; CACHE1_PUSH0          PFIFO[480h]   1386, 1416
    dd 003250h          ; CACHE1_PULL0          PFIFO[494h]   1387, 1417
    dd 003204h          ; CACHE1_PUSH1          PFIFO[481h]   1391
    dd 003240h          ; CACHE1_DMA_PUT        PFIFO[490h]   1392
    dd 003244h          ; CACHE1_DMA_GET        PFIFO[491h]   1393
    dd 00322ch          ; CACHE1_DMA_INSTANCE   PFIFO[48Bh]   1397
    dd 003000h          ; CACHE0_PUSH0          PFIFO[400h]   1398
    dd 003050h          ; CACHE0_PULL0          PFIFO[414h]   1399
    dd 002210h          ; PFIFO_RAMHT           PFIFO[084h]   1400
    dd 002214h          ; PFIFO_RAMFC           PFIFO[085h]   1401
    dd 002218h          ; PFIFO_RAMRO           PFIFO[086h]   1402
    dd 00250ch          ; PFIFO_SIZE            PFIFO[143h]   1403
    dd 003258h          ; CACHE1_HASH           PFIFO[496h]   1404
    dd 002140h          ; PFIFO_INTR_EN_0       PFIFO[050h]   1405
    dd 002100h          ; PFIFO_INTR_0          PFIFO[040h]   1406
    dd 003054h          ; CACHE0_PULL1          PFIFO[415h]   1407
    dd 003230h          ; CACHE1_DMA_CTL        PFIFO[48Ch]   1408
    dd 003280h          ; CACHE1_ENGINE         PFIFO[4A0h]   1409
    dd 003224h          ; CACHE1_DMA_FETCH      PFIFO[489h]   1413
    dd 003220h          ; CACHE1_DMA_PUSH       PFIFO[488h]   1415
    dd 003254h          ; CACHE1_PULL1          PFIFO[495h]   1418
    dd 800040h          ; USER channel 0 DMA PUT (nv_local.h WRITE_PUT)
N34W_WRITE_OFFSET_COUNT equ ($ - N34WWriteOffsets) / 4

; Write ranges accepted: start, limit (exclusive).
N34WWriteRanges label dword
    dd 100240h, 1002c0h ; PFB tile regions 0-7, address and limit 961-964
    dd 400900h, 400980h ; PGRAPH tile copy 0                  1301-1303
    dd 406900h, 406980h ; PGRAPH tile copy 1                  1301-1303
N34W_WRITE_RANGE_COUNT  equ ($ - N34WWriteRanges) / 8

N34WResult label dword
    dd N34W_MAGIC               ; 00 magic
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
N34WOpResults dd N34W_OP_MAX dup (0)
N34WBlock     dd N34W_BLOCK_DWORDS dup (0)
N34WSaved     dd (N34W_SCRATCH_BYTES / 4) dup (0)
N34WMmio      dd 0
N34WScratch   dd 0
N34WPush      dd 0
N34WConfig    dd 0
VxD_LOCKED_DATA_ENDS

VxD_LOCKED_CODE_SEG

; EAX = PCI configuration address. Returns EAX = configuration dword.
; 0CF8h saved and restored with interrupts off.
BeginProc N34W_Pci_Read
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
EndProc N34W_Pci_Read

; Scans buses 0-15, device slots 0-31, function 0, for 10DE:0322.
; Returns CF clear and EAX = configuration address, or CF set.
BeginProc N34W_Find
    push    ebx
    mov     ebx, 80000000h
N34W_Find_Next:
    mov     eax, ebx
    call    N34W_Pci_Read
    cmp     eax, N34W_ID
    je      short N34W_Find_Found
    add     ebx, 800h
    cmp     ebx, 80100000h
    jb      short N34W_Find_Next
    pop     ebx
    stc
    ret
N34W_Find_Found:
    mov     N34WResult[8], eax
    mov     eax, ebx
    pop     ebx
    clc
    ret
EndProc N34W_Find

; EAX = BAR as read. Returns CF clear and EAX = base if it is a 16 MiB-
; aligned, non-zero memory BAR.
BeginProc N34W_Memory_Base
    test    eax, N34W_BAR_IO
    jnz     short N34W_Memory_Base_Bad
    and     eax, NOT 0fh
    jz      short N34W_Memory_Base_Bad
    test    eax, N34W_BASE_ALIGN
    jnz     short N34W_Memory_Base_Bad
    clc
    ret
N34W_Memory_Base_Bad:
    stc
    ret
EndProc N34W_Memory_Base

; Finds and maps the card once. Returns CF clear when all three windows are
; mapped and the identity check passed.
BeginProc N34W_Map
    pushad
    cmp     N34WPush, 0
    jne     N34W_Map_Ok

    call    N34W_Find
    jc      N34W_Map_Fail
    mov     N34WConfig, eax
    mov     N34WResult[44], eax
    or      N34WResult[4], N34W_ST_FOUND

    mov     eax, N34WConfig
    or      eax, N34W_CFG_BAR1
    call    N34W_Pci_Read
    mov     N34WResult[16], eax
    call    N34W_Memory_Base
    jc      N34W_Map_Bad_Bar
    mov     edi, eax

    mov     eax, N34WConfig
    or      eax, N34W_CFG_BAR0
    call    N34W_Pci_Read
    mov     N34WResult[12], eax
    call    N34W_Memory_Base
    jc      N34W_Map_Bad_Bar

    VMMcall _MapPhysToLinear,<eax,N34W_MMIO_BYTES,0>
    cmp     eax, 0ffffffffh
    je      N34W_Map_Fail
    mov     N34WMmio, eax

    ; PMC_BOOT_0 names chipset 34h (nouveau base.c; measured 034200B1 on
    ; M-28DFMK), or no window of video memory is mapped.
    mov     edx, [eax]
    mov     N34WResult[20], edx
    and     edx, N34W_BOOT_CHIPSET_MASK
    cmp     edx, N34W_BOOT_CHIPSET_NV34
    jne     N34W_Map_Fail
    or      N34WResult[4], N34W_ST_IDENTITY

    mov     eax, edi
    add     eax, N34W_SCRATCH_OFFSET
    VMMcall _MapPhysToLinear,<eax,N34W_SCRATCH_BYTES,0>
    cmp     eax, 0ffffffffh
    je      N34W_Map_Fail
    mov     N34WScratch, eax

    mov     eax, edi
    add     eax, N34W_PUSH_OFFSET
    VMMcall _MapPhysToLinear,<eax,N34W_PUSH_BYTES,0>
    cmp     eax, 0ffffffffh
    je      N34W_Map_Fail
    mov     N34WPush, eax
    or      N34WResult[4], N34W_ST_MAPPED

N34W_Map_Ok:
    popad
    clc
    ret
N34W_Map_Bad_Bar:
    or      N34WResult[4], N34W_ST_BAD_BAR
N34W_Map_Fail:
    popad
    stc
    ret
EndProc N34W_Map

; EDX = offset. CF clear if readable.
BeginProc N34W_Read_Allowed
    push    ecx
    push    esi
    test    edx, 3
    jnz     short N34W_Read_Refused
    mov     esi, OFFSET32 N34WReadWindows
    mov     ecx, N34W_READ_WINDOW_COUNT
N34W_Read_Next:
    cmp     edx, [esi]
    jb      short N34W_Read_Skip
    cmp     edx, [esi+4]
    jb      short N34W_Read_Accepted
N34W_Read_Skip:
    add     esi, 8
    dec     ecx
    jnz     short N34W_Read_Next
N34W_Read_Refused:
    pop     esi
    pop     ecx
    stc
    ret
N34W_Read_Accepted:
    pop     esi
    pop     ecx
    clc
    ret
EndProc N34W_Read_Allowed

; EDX = offset. CF clear if writable: an exact offset from
; N34WWriteOffsets or one inside N34WWriteRanges.
BeginProc N34W_Write_Allowed
    push    ecx
    push    esi
    test    edx, 3
    jnz     short N34W_Write_Refused
    mov     esi, OFFSET32 N34WWriteOffsets
    mov     ecx, N34W_WRITE_OFFSET_COUNT
N34W_Write_Next:
    cmp     edx, [esi]
    je      short N34W_Write_Accepted
    add     esi, 4
    dec     ecx
    jnz     short N34W_Write_Next
    mov     esi, OFFSET32 N34WWriteRanges
    mov     ecx, N34W_WRITE_RANGE_COUNT
N34W_Write_Range_Next:
    cmp     edx, [esi]
    jb      short N34W_Write_Range_Skip
    cmp     edx, [esi+4]
    jb      short N34W_Write_Accepted
N34W_Write_Range_Skip:
    add     esi, 8
    dec     ecx
    jnz     short N34W_Write_Range_Next
N34W_Write_Refused:
    pop     esi
    pop     ecx
    stc
    ret
N34W_Write_Accepted:
    pop     esi
    pop     ecx
    clc
    ret
EndProc N34W_Write_Allowed

; EDX = offset, ECX = dwords (at least 1), EAX = window bytes. CF clear if
; the run lies inside the window and is aligned.
BeginProc N34W_Window_Allowed
    push    ebx
    test    edx, 3
    jnz     short N34W_Window_Refused
    test    ecx, ecx
    jz      short N34W_Window_Refused
    cmp     edx, eax
    jae     short N34W_Window_Refused
    mov     ebx, ecx
    shr     ebx, 30
    jnz     short N34W_Window_Refused
    mov     ebx, ecx
    shl     ebx, 2
    add     ebx, edx
    cmp     ebx, eax
    ja      short N34W_Window_Refused
    pop     ebx
    clc
    ret
N34W_Window_Refused:
    pop     ebx
    stc
    ret
EndProc N34W_Window_Allowed

; ESI = op (four dwords), EBX = the window's linear base, EAX = its bytes.
; The write, read and fill shapes every window op shares. Returns EAX = the
; op's result, CF set if refused.
BeginProc N34W_Window_Op
    push    ecx
    push    edx
    push    edi
    mov     edx, [esi+4]
    mov     ecx, [esi]
    cmp     ecx, N34W_OP_VRAM_WRITE
    je      short N34W_Window_Write
    cmp     ecx, N34W_OP_PRAMIN_WRITE
    je      short N34W_Window_Write
    cmp     ecx, N34W_OP_PUSH_WRITE
    je      short N34W_Window_Write
    cmp     ecx, N34W_OP_VRAM_READ
    je      short N34W_Window_Read
    cmp     ecx, N34W_OP_PRAMIN_READ
    je      short N34W_Window_Read
    cmp     ecx, N34W_OP_PUSH_READ
    je      short N34W_Window_Read

    ; A fill: b dwords of c.
    mov     ecx, [esi+8]
    call    N34W_Window_Allowed
    jc      short N34W_Window_Op_Refused
    lea     edi, [ebx+edx]
    mov     eax, [esi+12]
    cld
    rep     stosd
    xor     eax, eax
    jmp     short N34W_Window_Op_Done

N34W_Window_Write:
    mov     ecx, 1
    call    N34W_Window_Allowed
    jc      short N34W_Window_Op_Refused
    mov     eax, [esi+8]
    mov     [ebx+edx], eax
    xor     eax, eax
    jmp     short N34W_Window_Op_Done

N34W_Window_Read:
    mov     ecx, 1
    call    N34W_Window_Allowed
    jc      short N34W_Window_Op_Refused
    mov     eax, [ebx+edx]

N34W_Window_Op_Done:
    pop     edi
    pop     edx
    pop     ecx
    clc
    ret
N34W_Window_Op_Refused:
    pop     edi
    pop     edx
    pop     ecx
    stc
    ret
EndProc N34W_Window_Op

; ESI = op (four dwords). Returns EAX = the op's result, CF set if refused.
BeginProc N34W_Execute
    push    ebx
    push    ecx
    push    edx
    push    edi
    mov     eax, [esi]
    mov     edx, [esi+4]

    cmp     eax, N34W_OP_MMIO_READ
    jne     short N34W_Exec_Not_Read
    call    N34W_Read_Allowed
    jc      N34W_Exec_Refused
    mov     ebx, N34WMmio
    mov     eax, [ebx+edx]
    jmp     N34W_Exec_Done
N34W_Exec_Not_Read:

    cmp     eax, N34W_OP_MMIO_WRITE
    jne     short N34W_Exec_Not_Write
    call    N34W_Write_Allowed
    jc      N34W_Exec_Refused
    mov     ebx, N34WMmio
    mov     eax, [esi+8]
    mov     [ebx+edx], eax
    xor     eax, eax
    jmp     N34W_Exec_Done
N34W_Exec_Not_Write:

    ; The value copied is the op's result.
    cmp     eax, N34W_OP_MMIO_COPY
    jne     short N34W_Exec_Not_Copy
    call    N34W_Read_Allowed
    jc      N34W_Exec_Refused
    mov     edi, edx
    mov     edx, [esi+8]
    call    N34W_Write_Allowed
    jc      N34W_Exec_Refused
    mov     ebx, N34WMmio
    mov     eax, [ebx+edi]
    mov     [ebx+edx], eax
    jmp     N34W_Exec_Done
N34W_Exec_Not_Copy:

    ; The value written is the op's result.
    cmp     eax, N34W_OP_MMIO_MODIFY
    jne     short N34W_Exec_Not_Modify
    call    N34W_Write_Allowed
    jc      N34W_Exec_Refused
    call    N34W_Read_Allowed
    jc      N34W_Exec_Refused
    mov     ebx, N34WMmio
    mov     eax, [ebx+edx]
    and     eax, [esi+8]
    or      eax, [esi+12]
    mov     [ebx+edx], eax
    jmp     N34W_Exec_Done
N34W_Exec_Not_Modify:

    cmp     eax, N34W_OP_VRAM_WRITE
    je      short N34W_Exec_Vram
    cmp     eax, N34W_OP_VRAM_READ
    je      short N34W_Exec_Vram
    cmp     eax, N34W_OP_VRAM_FILL
    jne     short N34W_Exec_Not_Vram
N34W_Exec_Vram:
    mov     ebx, N34WScratch
    mov     eax, N34W_SCRATCH_BYTES
    call    N34W_Window_Op
    jc      N34W_Exec_Refused
    jmp     N34W_Exec_Done
N34W_Exec_Not_Vram:

    cmp     eax, N34W_OP_PRAMIN_WRITE
    je      short N34W_Exec_Pramin
    cmp     eax, N34W_OP_PRAMIN_READ
    je      short N34W_Exec_Pramin
    cmp     eax, N34W_OP_PRAMIN_FILL
    jne     short N34W_Exec_Not_Pramin
N34W_Exec_Pramin:
    mov     ebx, N34WMmio
    add     ebx, N34W_PRAMIN_OFFSET
    mov     eax, N34W_PRAMIN_BYTES
    call    N34W_Window_Op
    jc      N34W_Exec_Refused
    jmp     N34W_Exec_Done
N34W_Exec_Not_Pramin:

    cmp     eax, N34W_OP_PUSH_WRITE
    je      short N34W_Exec_Push
    cmp     eax, N34W_OP_PUSH_READ
    je      short N34W_Exec_Push
    cmp     eax, N34W_OP_PUSH_FILL
    jne     short N34W_Exec_Not_Push
N34W_Exec_Push:
    mov     ebx, N34WPush
    mov     eax, N34W_PUSH_BYTES
    call    N34W_Window_Op
    jc      N34W_Exec_Refused
    jmp     N34W_Exec_Done
N34W_Exec_Not_Push:

    cmp     eax, N34W_OP_VRAM_PATTERN
    jne     short N34W_Exec_Not_Pattern
    mov     ecx, [esi+8]
    mov     eax, N34W_SCRATCH_BYTES
    call    N34W_Window_Allowed
    jc      N34W_Exec_Refused
    mov     edi, N34WScratch
    add     edi, edx
    mov     eax, [esi+12]
N34W_Exec_Pattern_Next:
    mov     [edi], eax
    add     eax, N34W_PATTERN_STEP
    add     edi, 4
    dec     ecx
    jnz     short N34W_Exec_Pattern_Next
    xor     eax, eax
    jmp     N34W_Exec_Done
N34W_Exec_Not_Pattern:

    cmp     eax, N34W_OP_VRAM_BLOCK
    jne     short N34W_Exec_Not_Block
    mov     ecx, [esi+8]
    mov     eax, N34W_SCRATCH_BYTES
    call    N34W_Window_Allowed
    jc      N34W_Exec_Refused
    mov     eax, N34WResult[40]
    mov     ebx, eax
    add     ebx, ecx
    cmp     ebx, N34W_BLOCK_DWORDS
    ja      N34W_Exec_Refused
    mov     N34WResult[40], ebx
    push    esi
    mov     esi, N34WScratch
    add     esi, edx
    lea     edi, N34WBlock[eax*4]
    cld
    rep     movsd
    pop     esi
    jmp     N34W_Exec_Done
N34W_Exec_Not_Block:

    ; Returns the reads taken, or N34W_TIMEOUT.
    cmp     eax, N34W_OP_WAIT_MMIO
    jne     short N34W_Exec_Not_Wait_Mmio
    call    N34W_Read_Allowed
    jc      N34W_Exec_Refused
    mov     ebx, N34WMmio
    add     ebx, edx
    xor     eax, eax
N34W_Exec_Wait_Mmio_Next:
    mov     ecx, [ebx]
    and     ecx, [esi+8]
    cmp     ecx, [esi+12]
    je      N34W_Exec_Done
    inc     eax
    cmp     eax, N34W_WAIT_LIMIT
    jb      short N34W_Exec_Wait_Mmio_Next
    or      N34WResult[4], N34W_ST_TIMEOUT
    mov     eax, N34W_TIMEOUT
    jmp     N34W_Exec_Done
N34W_Exec_Not_Wait_Mmio:

    cmp     eax, N34W_OP_DELAY
    jne     short N34W_Exec_Not_Delay
    mov     ecx, edx
    test    ecx, ecx
    jz      N34W_Exec_Refused
    cmp     ecx, N34W_DELAY_MAX
    ja      N34W_Exec_Refused
    mov     ebx, N34WMmio
N34W_Exec_Delay_Next:
    mov     eax, [ebx]
    dec     ecx
    jnz     short N34W_Exec_Delay_Next
    jmp     N34W_Exec_Done
N34W_Exec_Not_Delay:

    cmp     eax, N34W_OP_SAVE
    jne     short N34W_Exec_Not_Save
    push    esi
    mov     esi, N34WScratch
    mov     edi, OFFSET32 N34WSaved
    mov     ecx, N34W_SCRATCH_BYTES / 4
    cld
    rep     movsd
    pop     esi
    or      N34WResult[4], N34W_ST_SAVED
    xor     eax, eax
    jmp     short N34W_Exec_Done
N34W_Exec_Not_Save:

    cmp     eax, N34W_OP_RESTORE
    jne     short N34W_Exec_Refused
    ; Only what was saved in this run goes back.
    test    N34WResult[4], N34W_ST_SAVED
    jz      short N34W_Exec_Refused
    push    esi
    mov     esi, OFFSET32 N34WSaved
    mov     edi, N34WScratch
    mov     ecx, N34W_SCRATCH_BYTES / 4
    cld
    rep     movsd
    pop     esi
    xor     eax, eax

N34W_Exec_Done:
    pop     edi
    pop     edx
    pop     ecx
    pop     ebx
    clc
    ret
N34W_Exec_Refused:
    pop     edi
    pop     edx
    pop     ecx
    pop     ebx
    stc
    ret
EndProc N34W_Execute

; EBP = DIOC input buffer, ECX = its byte count.
BeginProc N34W_Run
    pushad
    mov     eax, [ebp+N34W_IN_COUNT]
    cmp     eax, N34W_OP_MAX
    ja      short N34W_Run_Refused
    sub     ecx, N34W_IN_OPS
    shr     ecx, 4
    cmp     eax, ecx
    ja      short N34W_Run_Refused
    call    N34W_Map
    jc      short N34W_Run_Done

    mov     ecx, [ebp+N34W_IN_COUNT]
    lea     esi, [ebp+N34W_IN_OPS]
    mov     edi, OFFSET32 N34WOpResults
    xor     ebx, ebx
    jecxz   short N34W_Run_Complete
N34W_Run_Next:
    call    N34W_Execute
    jc      short N34W_Run_Refused_At
    mov     [edi], eax
    inc     ebx
    mov     N34WResult[32], ebx
    add     esi, N34W_OP_BYTES
    add     edi, 4
    dec     ecx
    jnz     short N34W_Run_Next
N34W_Run_Complete:
    or      N34WResult[4], N34W_ST_COMPLETE
    jmp     short N34W_Run_Done
N34W_Run_Refused_At:
    mov     N34WResult[36], ebx
N34W_Run_Refused:
    or      N34WResult[4], N34W_ST_REFUSED
N34W_Run_Done:
    popad
    ret
EndProc N34W_Run

BeginProc N34W_Reset_Result
    pushad
    mov     edi, OFFSET32 N34WResult + 4
    mov     ecx, N34W_RESULT_DWORDS - 1
    xor     eax, eax
    cld
    rep     stosd
    popad
    ret
EndProc N34W_Reset_Result

BeginProc N34W_W32_DeviceIoControl
    cmp     ecx, DIOC_OPEN
    je      N34W_Dioc_Ok
    cmp     ecx, DIOC_CLOSEHANDLE
    je      N34W_Dioc_Ok
    cmp     ecx, N34W_DIOC_RUN
    jne     N34W_Dioc_Fail

    pushad
    mov     ebx, esi
    mov     ebp, [ebx.lpvInBuffer]
    test    ebp, ebp
    jz      N34W_Dioc_Copy_Fail
    mov     ecx, [ebx.cbInBuffer]
    cmp     ecx, N34W_IN_OPS
    jb      N34W_Dioc_Copy_Fail
    mov     edi, [ebx.lpvOutBuffer]
    test    edi, edi
    jz      N34W_Dioc_Copy_Fail
    cmp     [ebx.cbOutBuffer], N34W_RESULT_DWORDS * 4
    jb      N34W_Dioc_Copy_Fail

    call    N34W_Reset_Result
    mov     ecx, [ebx.cbInBuffer]
    call    N34W_Run

    mov     edi, [ebx.lpvOutBuffer]
    mov     esi, OFFSET32 N34WResult
    mov     ecx, N34W_RESULT_DWORDS
    cld
    rep     movsd
    mov     eax, [ebx.lpcbBytesReturned]
    test    eax, eax
    jz      short N34W_Dioc_Copy_Done
    mov     dword ptr [eax], N34W_RESULT_DWORDS * 4
N34W_Dioc_Copy_Done:
    popad
N34W_Dioc_Ok:
    xor     eax, eax
    ret

N34W_Dioc_Copy_Fail:
    popad
N34W_Dioc_Fail:
    mov     eax, 1
    ret
EndProc N34W_W32_DeviceIoControl

BeginProc N34W_Dynamic_Init
    clc
    ret
EndProc N34W_Dynamic_Init

BeginProc N34W_Dynamic_Exit
    clc
    ret
EndProc N34W_Dynamic_Exit

Begin_Control_Dispatch N34W
    Control_Dispatch Sys_Dynamic_Device_Init, N34W_Dynamic_Init
    Control_Dispatch Sys_Dynamic_Device_Exit, N34W_Dynamic_Exit
    Control_Dispatch W32_DeviceIoControl, N34W_W32_DeviceIoControl
End_Control_Dispatch N34W

VxD_LOCKED_CODE_ENDS

end
