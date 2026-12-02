; HD Audio controller read-only DMA probe VxD (RNHD).
;
; GitHub 38 / WDMHDA#104, docs\plans\display-audio-hdmi-dp.md Phase 6. With
; DP audio packets turned on (docs\decisions\2026-12-02-cezanne-dp-audio-
; enabled.md), M-VEYK4N's monitor plays a hum that stops seconds into the
; music. This reads the GPU's HD Audio controller (1002:1637, the
; function WDMHDA drives) so the publisher can sample its stream
; descriptors over time: whether the output DMA keeps running and its
; position keeps moving, and the buffer descriptor list it walks.
;
; Reads only. Maps the controller's BAR0 (configuration 10h, memory, 32-
; or 64-bit with the high half zero, 16 KiB aligned) and copies registers
; 000h-27Fh: the global registers (GCAP .. DPUBASE) and sixteen stream
; descriptors from 080h. Every read of these is free of side effects in
; the HD Audio specification 1.0a (section 3.3): status bits clear only
; when written with 1. Then, if the caller names a stream, maps that
; stream's BDPL page and copies the first 128 BDL entries (16 bytes each,
; section 3.6.2), and on request the stream's cyclic buffer, so the
; publisher can see what the audio driver puts in it. Nothing is written
; to the device or to memory. 0CF8h is
; saved and restored around each configuration read.
;
; Refuses anything that is not 1002:1637 (Renoir/Cezanne HDMI/DP Audio,
; the reporter's lspci) or 1002:AA68 (the HD 5450's HDMI audio function,
; Phase 0 on the i5-4570, 2026-12-02), and BARs above 4 GiB.

.386p

.xlist
include VMM.INC
include VWIN32.INC
.list

Declare_Virtual_Device RNHD, 1, 0, HD_Control, \
                       Undefined_Device_ID, Undefined_Init_Order, , ,

HD_MAGIC                equ 44484e52h ; "RNHD"
HD_DIOC_READ            equ 1
HD_VENDOR_ATI           equ 1002h
HD_DEVICE_AUDIO         equ 1637h
HD_DEVICE_AUDIO_EG      equ 0aa68h
HD_CFG_BAR0             equ 10h
HD_CFG_BAR0_HIGH        equ 14h
HD_MMIO_BYTES           equ 00004000h
HD_BASE_ALIGN           equ 00003fffh
HD_BAR_IO               equ 00000001h
HD_BAR_TYPE_MASK        equ 00000006h
HD_BAR_TYPE_64          equ 00000004h
HD_REG_DWORDS           equ 0a0h        ; 000h-27Fh
HD_STREAM_FIRST         equ 80h
HD_STREAM_STRIDE        equ 20h
HD_STREAM_COUNT         equ 16
HD_SD_BDPL              equ 18h
HD_SD_BDPU              equ 1ch
HD_BDL_DWORDS           equ 512         ; 128 entries
HD_PAGE_MASK            equ 0fffh
HD_SD_CBL               equ 08h
HD_BUF_BYTES            equ 00020000h   ; 128 KiB copied at most
HD_BUF_DWORDS           equ (HD_BUF_BYTES / 4)

; Status bits returned to the publisher.
HD_ST_ATI               equ 00000001h
HD_ST_BASE_INVALID      equ 00000002h
HD_ST_MMIO_MAPPED       equ 00000004h
HD_ST_REGS_READ         equ 00000008h
HD_ST_NOT_AUDIO         equ 00000010h
HD_ST_ADDRESS_INVALID   equ 00000020h
HD_ST_BDL_READ          equ 00000040h
HD_ST_BDL_REFUSED       equ 00000080h
HD_ST_BUF_READ          equ 00000100h
HD_ST_BUF_REFUSED       equ 00000200h

; Input: configuration address, stream whose BDL to read (FFFFFFFFh none),
; and nonzero to also copy the stream's cyclic buffer: CBL bytes (at most
; 128 KiB) from the first BDL entry's address, which the publisher uses
; only when the entries are physically contiguous.
HD_IN_CONFIG            equ 0
HD_IN_STREAM            equ 4
HD_IN_BUFFER            equ 8
HD_IN_BYTES             equ 12

; Output layout, in dwords. Must match struct v9x_rnhd_result in
; hda_dma_probe_win32.c.
HD_HEADER_DWORDS        equ 8
HD_RESULT_DWORDS        equ (HD_HEADER_DWORDS + HD_REG_DWORDS + HD_BDL_DWORDS + HD_BUF_DWORDS)

VxD_LOCKED_DATA_SEG
HDResult label dword
    dd HD_MAGIC                 ; 00 magic
    dd 0                        ; 01 status
    dd 0                        ; 02 id dword at configuration 00h
    dd 0                        ; 03 BAR0 as read
    dd 0                        ; 04 BAR0 high half
    dd 0                        ; 05 0CF8h found and restored
    dd 0                        ; 06 BDL physical address read
    dd 0                        ; 07 reserved
HDRegs       dd HD_REG_DWORDS dup (0)
HDBdl        dd HD_BDL_DWORDS dup (0)
HDBuf        dd HD_BUF_DWORDS dup (0)
HDConfig     dd 0
HDStream     dd 0
HDBuffer     dd 0
HDCbl        dd 0
HDMmio       dd 0
VxD_LOCKED_DATA_ENDS

VxD_LOCKED_CODE_SEG

; EAX = PCI configuration address. Returns EAX = configuration dword.
; 0CF8h saved and restored with interrupts off.
BeginProc HD_Pci_Read
    push    ebx
    push    edx
    pushfd
    cli
    mov     ebx, eax
    mov     dx, 0cf8h
    in      eax, dx
    mov     HDResult[20], eax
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
EndProc HD_Pci_Read

; Copies the registers, then the named stream's BDL if it lies below
; 4 GiB.
BeginProc HD_Read
    pushad
    mov     esi, HDMmio
    mov     edi, OFFSET32 HDRegs
    mov     ecx, HD_REG_DWORDS
HD_Read_Next:
    mov     eax, [esi]
    mov     [edi], eax
    add     esi, 4
    add     edi, 4
    dec     ecx
    jnz     short HD_Read_Next
    or      HDResult[4], HD_ST_REGS_READ

    mov     eax, HDStream
    cmp     eax, HD_STREAM_COUNT
    jae     HD_Read_Done
    shl     eax, 5
    add     eax, HD_STREAM_FIRST
    mov     esi, HDMmio
    mov     edx, [esi+eax+HD_SD_CBL]
    mov     HDCbl, edx
    mov     edx, [esi+eax+HD_SD_BDPU]
    test    edx, edx
    jnz     HD_Read_Bdl_Refused
    mov     edx, [esi+eax+HD_SD_BDPL]
    mov     HDResult[24], edx
    and     edx, NOT 7fh
    jz      HD_Read_Bdl_Refused
    ; BDL is 128-byte aligned; 128 entries are 2 KiB, so map two pages to
    ; cover a list that starts late in its page.
    mov     ebx, edx
    and     ebx, HD_PAGE_MASK
    and     edx, NOT HD_PAGE_MASK
    VMMcall _MapPhysToLinear,<edx,2000h,0>
    cmp     eax, 0ffffffffh
    je      HD_Read_Bdl_Refused
    lea     esi, [eax+ebx]
    mov     edi, OFFSET32 HDBdl
    mov     ecx, HD_BDL_DWORDS
    cld
    rep     movsd
    or      HDResult[4], HD_ST_BDL_READ

    ; The cyclic buffer, from the first entry's address (below 4 GiB).
    cmp     HDBuffer, 0
    je      short HD_Read_Done
    cmp     HDBdl[4], 0
    jne     short HD_Read_Buf_Refused
    mov     edx, HDBdl[0]
    test    edx, HD_PAGE_MASK
    jnz     short HD_Read_Buf_Refused
    test    edx, edx
    jz      short HD_Read_Buf_Refused
    mov     ecx, HDCbl
    test    ecx, ecx
    jz      short HD_Read_Buf_Refused
    cmp     ecx, HD_BUF_BYTES
    jbe     short HD_Read_Buf_Size
    mov     ecx, HD_BUF_BYTES
HD_Read_Buf_Size:
    push    ecx
    VMMcall _MapPhysToLinear,<edx,ecx,0>
    pop     ecx
    cmp     eax, 0ffffffffh
    je      short HD_Read_Buf_Refused
    mov     esi, eax
    mov     edi, OFFSET32 HDBuf
    shr     ecx, 2
    cld
    rep     movsd
    or      HDResult[4], HD_ST_BUF_READ
    jmp     short HD_Read_Done
HD_Read_Buf_Refused:
    or      HDResult[4], HD_ST_BUF_REFUSED
    jmp     short HD_Read_Done
HD_Read_Bdl_Refused:
    or      HDResult[4], HD_ST_BDL_REFUSED
HD_Read_Done:
    popad
    ret
EndProc HD_Read

BeginProc HD_Capture
    pushad

    mov     eax, HDConfig
    test    eax, 80000000h
    jz      HD_Capture_Bad_Address
    test    eax, 7f0000ffh
    jnz     HD_Capture_Bad_Address

    call    HD_Pci_Read
    mov     HDResult[8], eax
    cmp     ax, HD_VENDOR_ATI
    jne     HD_Capture_Bad_Base
    or      HDResult[4], HD_ST_ATI
    shr     eax, 16
    cmp     ax, HD_DEVICE_AUDIO
    je      short HD_Capture_Check_Base
    cmp     ax, HD_DEVICE_AUDIO_EG
    je      short HD_Capture_Check_Base
    or      HDResult[4], HD_ST_NOT_AUDIO
    jmp     HD_Capture_Done

HD_Capture_Check_Base:
    mov     eax, HDConfig
    or      eax, HD_CFG_BAR0
    call    HD_Pci_Read
    mov     HDResult[12], eax
    test    eax, HD_BAR_IO
    jnz     HD_Capture_Bad_Base
    mov     edx, eax
    and     edx, HD_BAR_TYPE_MASK
    jz      short HD_Capture_Low_Base
    cmp     edx, HD_BAR_TYPE_64
    jne     HD_Capture_Bad_Base
    mov     eax, HDConfig
    or      eax, HD_CFG_BAR0_HIGH
    call    HD_Pci_Read
    mov     HDResult[16], eax
    test    eax, eax
    jnz     HD_Capture_Bad_Base
    mov     eax, HDResult[12]

HD_Capture_Low_Base:
    and     eax, NOT 0fh
    jz      HD_Capture_Bad_Base
    test    eax, HD_BASE_ALIGN
    jnz     HD_Capture_Bad_Base

    VMMcall _MapPhysToLinear,<eax,HD_MMIO_BYTES,0>
    cmp     eax, 0ffffffffh
    je      HD_Capture_Done
    mov     HDMmio, eax
    or      HDResult[4], HD_ST_MMIO_MAPPED
    call    HD_Read
    jmp     short HD_Capture_Done

HD_Capture_Bad_Address:
    or      HDResult[4], HD_ST_ADDRESS_INVALID
    jmp     short HD_Capture_Done
HD_Capture_Bad_Base:
    or      HDResult[4], HD_ST_BASE_INVALID
HD_Capture_Done:
    popad
    ret
EndProc HD_Capture

BeginProc HD_Reset_Result
    pushad
    mov     edi, OFFSET32 HDResult + 4
    mov     ecx, HD_RESULT_DWORDS - 1
    xor     eax, eax
    cld
    rep     stosd
    mov     HDMmio, eax
    popad
    ret
EndProc HD_Reset_Result

BeginProc HD_W32_DeviceIoControl
    cmp     ecx, DIOC_OPEN
    je      HD_Dioc_Ok
    cmp     ecx, DIOC_CLOSEHANDLE
    je      HD_Dioc_Ok
    cmp     ecx, HD_DIOC_READ
    jne     HD_Dioc_Fail

    pushad
    mov     ebx, esi
    mov     ebp, [ebx.lpvInBuffer]
    test    ebp, ebp
    jz      short HD_Dioc_Copy_Fail
    cmp     [ebx.cbInBuffer], HD_IN_BYTES
    jb      short HD_Dioc_Copy_Fail
    mov     edi, [ebx.lpvOutBuffer]
    test    edi, edi
    jz      short HD_Dioc_Copy_Fail
    cmp     [ebx.cbOutBuffer], HD_RESULT_DWORDS * 4
    jb      short HD_Dioc_Copy_Fail

    call    HD_Reset_Result
    mov     eax, [ebp+HD_IN_CONFIG]
    mov     HDConfig, eax
    mov     eax, [ebp+HD_IN_STREAM]
    mov     HDStream, eax
    mov     eax, [ebp+HD_IN_BUFFER]
    mov     HDBuffer, eax
    call    HD_Capture

    mov     edi, [ebx.lpvOutBuffer]
    mov     esi, OFFSET32 HDResult
    mov     ecx, HD_RESULT_DWORDS
    cld
    rep     movsd
    mov     eax, [ebx.lpcbBytesReturned]
    test    eax, eax
    jz      short HD_Dioc_Copy_Done
    mov     dword ptr [eax], HD_RESULT_DWORDS * 4
HD_Dioc_Copy_Done:
    popad
HD_Dioc_Ok:
    xor     eax, eax
    ret

HD_Dioc_Copy_Fail:
    popad
HD_Dioc_Fail:
    mov     eax, 1
    ret
EndProc HD_W32_DeviceIoControl

BeginProc HD_Dynamic_Init
    clc
    ret
EndProc HD_Dynamic_Init

BeginProc HD_Dynamic_Exit
    clc
    ret
EndProc HD_Dynamic_Exit

Begin_Control_Dispatch HD
    Control_Dispatch Sys_Dynamic_Device_Init, HD_Dynamic_Init
    Control_Dispatch Sys_Dynamic_Device_Exit, HD_Dynamic_Exit
    Control_Dispatch W32_DeviceIoControl, HD_W32_DeviceIoControl
End_Control_Dispatch HD

VxD_LOCKED_CODE_ENDS

end
