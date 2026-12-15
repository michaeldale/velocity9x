; VMware SVGA II mapping VxD for V9XSV3D.EXE.
;
; Loaded dynamically by V9XSV3D.EXE. It does one thing: map a physical range
; of PCI 15AD:0405's frame buffer (BAR1) or command FIFO (BAR2) and return
; the linear address, which a Win32 process reads and writes as the HAL does
; the mini-VDD's mappings. It finds the adapter itself with configuration
; mechanism 1 and refuses any range outside the two BARs, so a wrong address
; from the publisher cannot map anything else.
;
; Writes nothing but 0CF8h, saved and restored with interrupts off around
; every configuration read. _MapPhysToLinear mappings last until Windows
; restarts.

.386p

.xlist
include VMM.INC
include VWIN32.INC
.list

Declare_Virtual_Device SV3MAP, 1, 0, Sv3_Control, \
                       Undefined_Device_ID, Undefined_Init_Order, , ,

SV3_DIOC_MAP            equ 1
SV3_PCI_ID              equ 040515adh
SV3_FB_BYTES            equ 01000000h   ; VRAM: 16 MiB (Phase 0 record)
SV3_FIFO_BYTES          equ 00040000h   ; MemSize: 256 KiB (Phase 0 record)

; Input: physical base, byte count. Output: linear address, status.
SV3_IN_BYTES            equ 8
SV3_OUT_BYTES           equ 8
SV3_ST_MAPPED           equ 1
SV3_ST_NO_ADAPTER       equ 2
SV3_ST_RANGE            equ 3
SV3_ST_REFUSED          equ 4

VxD_LOCKED_DATA_SEG
Sv3Physical dd 0
Sv3Bytes    dd 0
Sv3Linear   dd 0
Sv3Status   dd 0
VxD_LOCKED_DATA_ENDS

VxD_LOCKED_CODE_SEG

; EAX = PCI configuration address. Returns EAX = configuration dword.
BeginProc Sv3_Pci_Read
    push    ebx
    push    edx
    pushfd
    cli
    mov     ebx, eax
    mov     dx, 0cf8h
    in      eax, dx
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
EndProc Sv3_Pci_Read

; EAX = a BAR's physical base, ECX = its size. Carry clear when
; Sv3Physical/Sv3Bytes lies inside it.
BeginProc Sv3_Inside
    push    edx
    mov     edx, Sv3Physical
    sub     edx, eax
    jb      short Sv3_Inside_No
    cmp     edx, ecx
    jae     short Sv3_Inside_No
    sub     ecx, edx
    cmp     Sv3Bytes, ecx
    ja      short Sv3_Inside_No
    pop     edx
    clc
    ret
Sv3_Inside_No:
    pop     edx
    stc
    ret
EndProc Sv3_Inside

BeginProc Sv3_Map
    pushad
    mov     Sv3Linear, 0
    mov     Sv3Status, SV3_ST_NO_ADAPTER
    mov     ebx, 80000000h
Sv3_Map_Next:
    mov     eax, ebx
    call    Sv3_Pci_Read
    cmp     eax, SV3_PCI_ID
    je      short Sv3_Map_Found
    add     ebx, 0800h
    cmp     ebx, 81000000h
    jb      short Sv3_Map_Next
    popad
    ret

Sv3_Map_Found:
    mov     Sv3Status, SV3_ST_RANGE
    cmp     Sv3Bytes, 0
    je      short Sv3_Map_Done
    lea     eax, [ebx+14h]
    call    Sv3_Pci_Read
    and     eax, 0fffffff0h
    mov     ecx, SV3_FB_BYTES
    call    Sv3_Inside
    jnc     short Sv3_Map_Range_Ok
    lea     eax, [ebx+18h]
    call    Sv3_Pci_Read
    and     eax, 0fffffff0h
    mov     ecx, SV3_FIFO_BYTES
    call    Sv3_Inside
    jc      short Sv3_Map_Done
Sv3_Map_Range_Ok:
    mov     Sv3Status, SV3_ST_REFUSED
    VMMcall _MapPhysToLinear,<Sv3Physical,Sv3Bytes,0>
    cmp     eax, 0ffffffffh
    je      short Sv3_Map_Done
    test    eax, eax
    jz      short Sv3_Map_Done
    mov     Sv3Linear, eax
    mov     Sv3Status, SV3_ST_MAPPED
Sv3_Map_Done:
    popad
    ret
EndProc Sv3_Map

BeginProc Sv3_W32_DeviceIoControl
    cmp     ecx, DIOC_OPEN
    je      short Sv3_Dioc_Ok
    cmp     ecx, DIOC_CLOSEHANDLE
    je      short Sv3_Dioc_Ok
    cmp     ecx, SV3_DIOC_MAP
    jne     short Sv3_Dioc_Fail

    pushad
    mov     ebx, esi
    mov     esi, [ebx.lpvInBuffer]
    test    esi, esi
    jz      short Sv3_Dioc_Copy_Fail
    cmp     [ebx.cbInBuffer], SV3_IN_BYTES
    jb      short Sv3_Dioc_Copy_Fail
    mov     edi, [ebx.lpvOutBuffer]
    test    edi, edi
    jz      short Sv3_Dioc_Copy_Fail
    cmp     [ebx.cbOutBuffer], SV3_OUT_BYTES
    jb      short Sv3_Dioc_Copy_Fail

    mov     eax, [esi]
    mov     Sv3Physical, eax
    mov     eax, [esi+4]
    mov     Sv3Bytes, eax
    call    Sv3_Map
    mov     eax, Sv3Linear
    mov     [edi], eax
    mov     eax, Sv3Status
    mov     [edi+4], eax
    mov     eax, [ebx.lpcbBytesReturned]
    test    eax, eax
    jz      short Sv3_Dioc_Copy_Done
    mov     dword ptr [eax], SV3_OUT_BYTES
Sv3_Dioc_Copy_Done:
    popad
Sv3_Dioc_Ok:
    xor     eax, eax
    ret

Sv3_Dioc_Copy_Fail:
    popad
Sv3_Dioc_Fail:
    mov     eax, 1
    ret
EndProc Sv3_W32_DeviceIoControl

BeginProc Sv3_Dynamic_Init
    clc
    ret
EndProc Sv3_Dynamic_Init

BeginProc Sv3_Dynamic_Exit
    clc
    ret
EndProc Sv3_Dynamic_Exit

Begin_Control_Dispatch Sv3
    Control_Dispatch Sys_Dynamic_Device_Init, Sv3_Dynamic_Init
    Control_Dispatch Sys_Dynamic_Device_Exit, Sv3_Dynamic_Exit
    Control_Dispatch W32_DeviceIoControl, Sv3_W32_DeviceIoControl
End_Control_Dispatch Sv3

VxD_LOCKED_CODE_ENDS

end
