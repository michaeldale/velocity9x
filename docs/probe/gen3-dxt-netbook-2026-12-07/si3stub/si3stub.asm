; A stand-in for 3DMark03 3.6.2's SI3.DLL (Futuremark SystemInfo), whose
; real build needs Windows 2000 (subsystem 5.0, GetConsoleWindow). Every
; method 3DMark03.EXE imports, as MSVC __thiscall (this in ECX, callee
; pops its stack arguments), answering empty: no system information, no
; online posting. Test use on the netbook only.
        .386
        .model flat

        .data
empty_a db 0
os_a    db 'Windows 98', 0
        align 2
empty_w dw 0

        .code

        public DllEntry
DllEntry:
        mov eax, 1
        ret 12

; Constructors: return this.
        public ctor0
ctor0:  mov eax, ecx
        ret 0
        public ctor8
ctor8:  mov eax, ecx
        ret 8
        public ctor20
ctor20: mov eax, ecx
        ret 20

; void, by stack bytes.
        public void0
void0:  ret 0
        public void4
void4:  ret 4
        public void12
void12: ret 12
        public void20
void20: ret 20

; Zero (unsigned, enum, int).
        public zero0
zero0:  xor eax, eax
        ret 0
        public zero4
zero4:  xor eax, eax
        ret 4
        public zero8
zero8:  xor eax, eax
        ret 8

; True (bool and int results).
        public true0
true0:  mov eax, 1
        ret 0
        public true4
true4:  mov eax, 1
        ret 4

; Strings.
        public stra0
stra0:  mov eax, offset empty_a
        ret 0
        public os0
os0:    mov eax, offset os_a
        ret 0
        public strw0
strw0:  mov eax, offset empty_w
        ret 0
        public strw4
strw4:  mov eax, offset empty_w
        ret 4

        end DllEntry
