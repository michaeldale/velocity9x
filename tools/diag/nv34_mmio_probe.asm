; NVIDIA GeForce FX 5200 (NV34) register probe VxD.
;
; Maps BAR0, the 16 MiB register window, and reads a caller's list of
; offsets, each twice. The RIVA 128 probe (nv3_mmio_probe.asm) is the model;
; this one has no BAR1 window and no write test.
;
; Writes: nothing, ever. 0CF8h is saved and restored around each
; configuration read. Mapping a physical range with _MapPhysToLinear changes
; no device state.
;
; The caller names the device by its configuration address; the VxD reads
; the id and BAR0 itself and refuses anything that is not PCI 10DE:0322 with
; a 16 MiB-aligned memory BAR0. Once BAR0 is mapped, PMC_BOOT_0 (BAR0 + 0)
; must name chipset 34h in bits 28:20, nouveau's rule (nvkm/engine/device/
; base.c: chipset = (boot0 & 0x1ff00000) >> 20, case 0x034), or nothing else
; is read: a window that decodes something else is never sampled.
;
; Offsets are accepted only inside N34Windows below. Left out on purpose:
;   0C0000h-0C0FFFh  PRMVIO, the VGA sequencer and graphics ports, indexed;
;   601000h-601FFFh  PRMCIO, the VGA CRTC ports, indexed, and input status
;                    1, whose read resets the attribute flip-flop;
;   681000h-681FFFh  PRMDIO, the palette ports, whose reads advance;
;   003800h and up   CACHE1's method and data arrays;
;   400F50h-400F57h  PGRAPH PIPE_ADDRESS/DATA, an indexed port;
;   800000h and up   the USER area, the channels' submission ports.
; PFIFO and PGRAPH are in the list but V9XN34MM.EXE asks for them only when
; PMC_ENABLE shows them on: an engine whose enable bit is off "disappears
; from MMIO space" (envytools pmc.rst). PRAMIN (700000h-7FFFFFh) is video
; memory, the instance memory nouveau keeps over the end of VRAM
; (nvkm/subdev/instmem/nv04.c). Offsets are nouveau's (engine/fifo/
; regsnv04.h, engine/gr/regs.h, nouveau_reg.h) and Linux riva_hw.c's
; (PCRTC, PRAMDAC).

.386p

.xlist
include VMM.INC
include VWIN32.INC
.list

Declare_Virtual_Device N34MM, 1, 0, N34_Control, \
                       Undefined_Device_ID, Undefined_Init_Order, , ,

N34_MAGIC               equ 4d4d3433h ; "34MM"
N34_DIOC_CAPTURE        equ 1
N34_ID                  equ 032210deh ; device 0322h, vendor 10DEh
N34_CFG_REVISION        equ 08h
N34_CFG_BAR0            equ 10h
N34_CFG_BAR1            equ 14h
N34_MMIO_BYTES          equ 01000000h
N34_BASE_ALIGN          equ 00ffffffh
N34_BAR_IO              equ 00000001h
N34_BOOT_CHIPSET_MASK   equ 1ff00000h
N34_BOOT_CHIPSET_NV34   equ 03400000h
N34_OFFSET_MAX          equ 256

; Status bits returned to the publisher.
N34_ST_ID_MATCH         equ 00000001h
N34_ST_BASE_INVALID     equ 00000002h
N34_ST_MMIO_MAPPED      equ 00000004h
N34_ST_IDENTITY_MATCH   equ 00000008h
N34_ST_OFFSETS_REFUSED  equ 00000010h
N34_ST_SNAPSHOT_TAKEN   equ 00000020h
N34_ST_NOT_NV34         equ 00000080h
N34_ST_ADDRESS_INVALID  equ 00000100h

; Input from V9XN34MM.EXE.
N34_IN_CONFIG           equ 0
N34_IN_COUNT            equ 4
N34_IN_OFFSETS          equ 8
N34_IN_MIN_BYTES        equ 8

; Output layout, in dwords. Must match struct v9x_n34mm_result in
; nv34_mmio_probe_win32.c.
N34_HEADER_DWORDS       equ 16
N34_RESULT_DWORDS       equ (N34_HEADER_DWORDS + N34_OFFSET_MAX * 3)

VxD_LOCKED_DATA_SEG
; Accepted BAR0 windows: start, limit (exclusive).
N34Windows label dword
    dd 000000h, 000008h ; PMC_BOOT_0, PMC_BOOT_1
    dd 000100h, 000104h ; PMC_INTR_0
    dd 000140h, 000144h ; PMC_INTR_EN_0
    dd 000200h, 000204h ; PMC_ENABLE
    dd 001080h, 001090h ; PBUS_DEBUG_0 .. 3
    dd 001100h, 001104h ; PBUS_INTR_0
    dd 001140h, 001144h ; PBUS_INTR_EN_0
    dd 001218h, 00121ch ; PBUS 1218h, nouveau's memory-type read on NV20
    dd 002040h, 002054h ; PFIFO delay, DMA timeslice, next channel
    dd 002080h, 002084h ; PFIFO_DEBUG_0
    dd 002100h, 002104h ; PFIFO_INTR_0
    dd 002140h, 002144h ; PFIFO_INTR_EN_0
    dd 002200h, 002224h ; PFIFO config, RAMHT, RAMFC, RAMRO, NV40 RAMFC
    dd 002400h, 002404h ; PFIFO runout status
    dd 002500h, 002510h ; PFIFO_CACHES, MODE, DMA, SIZE
    dd 003000h, 003004h ; CACHE0_PUSH0
    dd 003040h, 003058h ; CACHE0_PULL0 (NV03 and NV04), PULL1
    dd 003200h, 003214h ; CACHE1_PUSH0, PUSH1, PUT
    dd 003220h, 003234h ; CACHE1 DMA push, fetch, state, instance, ctl
    dd 003240h, 00325ch ; CACHE1 DMA put, get, ref, subroutine, pull, hash
    dd 003270h, 003284h ; CACHE1_GET, CACHE1_ENGINE
    dd 0032a0h, 0032a4h ; CACHE1_DMA_DCOUNT
    dd 009100h, 009104h ; PTIMER_INTR_0
    dd 009140h, 009144h ; PTIMER_INTR_EN_0
    dd 009200h, 009214h ; PTIMER numerator, denominator
    dd 009400h, 009414h ; PTIMER time 0 .. 1
    dd 100000h, 100004h ; PFB_BOOT_0
    dd 100080h, 100084h ; PFB_DEBUG_0
    dd 100200h, 100210h ; PFB_CONFIG_0, CONFIG_1, 208h, FIFO_DATA
    dd 100240h, 1002c0h ; PFB tile regions 0-7
    dd 100300h, 100324h ; PFB Z compression 0-7, 320h
    dd 101000h, 101004h ; PEXTDEV straps
    dd 400080h, 400094h ; PGRAPH_DEBUG_0 .. 4
    dd 400100h, 40010ch ; PGRAPH_INTR, NSTATUS, NSOURCE
    dd 400140h, 40014ch ; PGRAPH_INTR_EN, CTX_CONTROL, CTX_USER
    dd 400640h, 40069ch ; PGRAPH BOFFSET0-5, BBASE0-5, BPITCH0-4, BLIMIT0-5
    dd 400700h, 400728h ; PGRAPH STATUS .. FIFO
    dd 400780h, 40078ch ; PGRAPH channel context table, pointer, xfer
    dd 600100h, 600104h ; PCRTC_INTR_0
    dd 600140h, 600144h ; PCRTC_INTR_EN_0
    dd 600800h, 600814h ; PCRTC start, 804h, 808h, 80Ch, cursor config
    dd 600860h, 600864h ; PCRTC head
    dd 680500h, 680510h ; PRAMDAC NVPLL, MPLL, VPLL, PLL select
    dd 680520h, 680524h ; PRAMDAC VPLL2
    dd 680600h, 680604h ; PRAMDAC general control
    dd 700000h, 800000h ; PRAMIN, 1 MiB of instance memory
N34_WINDOW_COUNT        equ 46

N34Result label dword
    dd N34_MAGIC                ; 00 magic
    dd 0                        ; 01 status
    dd 0                        ; 02 id dword at configuration 00h
    dd 0                        ; 03 BAR0 as read
    dd 0                        ; 04 offsets accepted
    dd 0                        ; 05 PMC_BOOT_0 through the BAR
    dd 0                        ; 06 0CF8h found and restored
    dd 0                        ; 07 first offset refused, if any
    dd 0                        ; 08 configuration address used
    dd 0                        ; 09 BAR1 as read
    dd 0                        ; 10 class and revision at 08h
    dd 0                        ; 11 reserved
    dd 0                        ; 12 reserved
    dd 0                        ; 13 reserved
    dd 0                        ; 14 reserved
    dd 0                        ; 15 reserved
N34Offsets   dd N34_OFFSET_MAX dup (0)
N34First     dd N34_OFFSET_MAX dup (0)
N34Second    dd N34_OFFSET_MAX dup (0)
N34Config    dd 0
N34Mmio      dd 0
VxD_LOCKED_DATA_ENDS

VxD_LOCKED_CODE_SEG

; EAX = PCI configuration address. Returns EAX = configuration dword.
; 0CF8h saved and restored with interrupts off.
BeginProc N34_Pci_Read
    push    ebx
    push    edx
    pushfd
    cli
    mov     ebx, eax
    mov     dx, 0cf8h
    in      eax, dx
    mov     N34Result[24], eax
    xchg    eax, ebx
    out     dx, eax
    mov     dx, 0cfch
    in      eax, dx
    xchg    eax, ebx
    mov     dx, 0cf8h
    out     dx, eax
    mov     eax, ebx
    popfd
    pop     edx
    pop     ebx
    ret
EndProc N34_Pci_Read

; EDX = offset. Returns CF clear if it lies in an accepted window.
BeginProc N34_Offset_Allowed
    push    ecx
    push    esi
    test    edx, 3
    jnz     short N34_Offset_Refused
    mov     esi, OFFSET32 N34Windows
    mov     ecx, N34_WINDOW_COUNT
N34_Offset_Next:
    cmp     edx, [esi]
    jb      short N34_Offset_Skip
    cmp     edx, [esi+4]
    jb      short N34_Offset_Accepted
N34_Offset_Skip:
    add     esi, 8
    dec     ecx
    jnz     short N34_Offset_Next
N34_Offset_Refused:
    pop     esi
    pop     ecx
    stc
    ret
N34_Offset_Accepted:
    pop     esi
    pop     ecx
    clc
    ret
EndProc N34_Offset_Allowed

; EBP = DIOC input buffer, ECX = its byte count. Copies the offset list,
; refusing the whole list if any entry is unaligned or outside the windows.
BeginProc N34_Accept_Offsets
    pushad
    mov     N34Result[16], 0
    sub     ecx, N34_IN_OFFSETS
    shr     ecx, 2
    mov     eax, [ebp+N34_IN_COUNT]
    cmp     eax, N34_OFFSET_MAX
    ja      short N34_Accept_Refused
    cmp     eax, ecx
    ja      short N34_Accept_Refused
    mov     ecx, eax
    lea     esi, [ebp+N34_IN_OFFSETS]
    mov     edi, OFFSET32 N34Offsets
    jecxz   short N34_Accept_Done
N34_Accept_Next:
    mov     edx, [esi]
    call    N34_Offset_Allowed
    jc      short N34_Accept_Refused_At
    mov     [edi], edx
    add     esi, 4
    add     edi, 4
    dec     ecx
    jnz     short N34_Accept_Next
N34_Accept_Done:
    mov     eax, [ebp+N34_IN_COUNT]
    mov     N34Result[16], eax
    popad
    ret
N34_Accept_Refused_At:
    mov     N34Result[28], edx
N34_Accept_Refused:
    or      N34Result[4], N34_ST_OFFSETS_REFUSED
    popad
    ret
EndProc N34_Accept_Offsets

; EDI = destination. Reads every accepted offset through the BAR0 mapping.
BeginProc N34_Read_Snapshot
    pushad
    mov     ecx, N34Result[16]
    mov     ebx, OFFSET32 N34Offsets
    mov     esi, N34Mmio
    jecxz   short N34_Read_Snapshot_Done
N34_Read_Snapshot_Next:
    mov     eax, [ebx]
    mov     eax, [esi+eax]
    mov     [edi], eax
    add     ebx, 4
    add     edi, 4
    dec     ecx
    jnz     short N34_Read_Snapshot_Next
N34_Read_Snapshot_Done:
    popad
    ret
EndProc N34_Read_Snapshot

; EAX = BAR as read. Returns CF clear and EAX = base if it is a 16 MiB-
; aligned, non-zero memory BAR.
BeginProc N34_Memory_Base
    test    eax, N34_BAR_IO
    jnz     short N34_Memory_Base_Bad
    and     eax, NOT 0fh
    jz      short N34_Memory_Base_Bad
    test    eax, N34_BASE_ALIGN
    jnz     short N34_Memory_Base_Bad
    clc
    ret
N34_Memory_Base_Bad:
    stc
    ret
EndProc N34_Memory_Base

BeginProc N34_Capture
    pushad

    ; A configuration address: enable bit set, register field zero, and
    ; nothing in the reserved bits 30:24.
    mov     eax, N34Config
    mov     N34Result[32], eax
    test    eax, 80000000h
    jz      N34_Capture_Bad_Address
    test    eax, 7f0000ffh
    jnz     N34_Capture_Bad_Address

    call    N34_Pci_Read
    mov     N34Result[8], eax
    cmp     eax, N34_ID
    je      short N34_Capture_Check_Base
    or      N34Result[4], N34_ST_NOT_NV34
    jmp     N34_Capture_Done

N34_Capture_Check_Base:
    or      N34Result[4], N34_ST_ID_MATCH
    mov     eax, N34Config
    or      eax, N34_CFG_REVISION
    call    N34_Pci_Read
    mov     N34Result[40], eax
    mov     eax, N34Config
    or      eax, N34_CFG_BAR1
    call    N34_Pci_Read
    mov     N34Result[36], eax
    mov     eax, N34Config
    or      eax, N34_CFG_BAR0
    call    N34_Pci_Read
    mov     N34Result[12], eax
    call    N34_Memory_Base
    jc      N34_Capture_Bad_Base

    VMMcall _MapPhysToLinear,<eax,N34_MMIO_BYTES,0>
    cmp     eax, 0ffffffffh
    je      N34_Capture_Done
    mov     N34Mmio, eax
    or      N34Result[4], N34_ST_MMIO_MAPPED

    ; PMC_BOOT_0: chipset 34h.
    mov     edx, [eax]
    mov     N34Result[20], edx
    and     edx, N34_BOOT_CHIPSET_MASK
    cmp     edx, N34_BOOT_CHIPSET_NV34
    jne     short N34_Capture_Done
    or      N34Result[4], N34_ST_IDENTITY_MATCH

    mov     edi, OFFSET32 N34First
    call    N34_Read_Snapshot
    mov     edi, OFFSET32 N34Second
    call    N34_Read_Snapshot
    or      N34Result[4], N34_ST_SNAPSHOT_TAKEN
    jmp     short N34_Capture_Done

N34_Capture_Bad_Address:
    or      N34Result[4], N34_ST_ADDRESS_INVALID
    jmp     short N34_Capture_Done
N34_Capture_Bad_Base:
    or      N34Result[4], N34_ST_BASE_INVALID
N34_Capture_Done:
    popad
    ret
EndProc N34_Capture

BeginProc N34_Reset_Result
    pushad
    mov     edi, OFFSET32 N34Result + 4
    mov     ecx, N34_RESULT_DWORDS - 1
    xor     eax, eax
    cld
    rep     stosd
    mov     N34Mmio, eax
    popad
    ret
EndProc N34_Reset_Result

BeginProc N34_W32_DeviceIoControl
    cmp     ecx, DIOC_OPEN
    je      N34_Dioc_Ok
    cmp     ecx, DIOC_CLOSEHANDLE
    je      N34_Dioc_Ok
    cmp     ecx, N34_DIOC_CAPTURE
    jne     N34_Dioc_Fail

    pushad
    mov     ebx, esi
    mov     ebp, [ebx.lpvInBuffer]
    test    ebp, ebp
    jz      N34_Dioc_Copy_Fail
    mov     ecx, [ebx.cbInBuffer]
    cmp     ecx, N34_IN_MIN_BYTES
    jb      N34_Dioc_Copy_Fail
    mov     edi, [ebx.lpvOutBuffer]
    test    edi, edi
    jz      N34_Dioc_Copy_Fail
    cmp     [ebx.cbOutBuffer], N34_RESULT_DWORDS * 4
    jb      N34_Dioc_Copy_Fail

    call    N34_Reset_Result
    mov     eax, [ebp+N34_IN_CONFIG]
    mov     N34Config, eax
    call    N34_Accept_Offsets
    test    N34Result[4], N34_ST_OFFSETS_REFUSED
    jnz     short N34_Dioc_Copy_Out
    call    N34_Capture

N34_Dioc_Copy_Out:
    mov     edi, [ebx.lpvOutBuffer]
    mov     esi, OFFSET32 N34Result
    mov     ecx, N34_RESULT_DWORDS
    cld
    rep     movsd
    mov     eax, [ebx.lpcbBytesReturned]
    test    eax, eax
    jz      short N34_Dioc_Copy_Done
    mov     dword ptr [eax], N34_RESULT_DWORDS * 4
N34_Dioc_Copy_Done:
    popad
N34_Dioc_Ok:
    xor     eax, eax
    ret

N34_Dioc_Copy_Fail:
    popad
N34_Dioc_Fail:
    mov     eax, 1
    ret
EndProc N34_W32_DeviceIoControl

BeginProc N34_Dynamic_Init
    clc
    ret
EndProc N34_Dynamic_Init

BeginProc N34_Dynamic_Exit
    clc
    ret
EndProc N34_Dynamic_Exit

Begin_Control_Dispatch N34
    Control_Dispatch Sys_Dynamic_Device_Init, N34_Dynamic_Init
    Control_Dispatch Sys_Dynamic_Device_Exit, N34_Dynamic_Exit
    Control_Dispatch W32_DeviceIoControl, N34_W32_DeviceIoControl
End_Control_Dispatch N34

VxD_LOCKED_CODE_ENDS

end
