; Velocity9x mini-VDD protected-mode API: one definition of the contract
; between the two sides that speak it.
;
;   src\minivdd32\loader.asm    ring 0, assembled by the Windows 98 DDK's
;                               MASM 6 (ML.EXE)
;   src\display16\runtime.asm   the 16-bit display driver, assembled by Open
;                               Watcom's wasm
;
; Both sides used to carry their own copy of these numbers. Nothing detected a
; disagreement: a mini-VDD that renamed a function number, or a driver that
; read a field from the wrong offset, would assemble, link, install and then
; misread the BIOS answers at boot with no diagnostic that pointed here. The
; whole file therefore exists to make that class of bug impossible rather than
; merely unlikely, which is also why it is included rather than duplicated -
; see the contract assertions in scripts\check-tree.ps1.
;
; Only EQU definitions and comments appear below. That is the intersection of
; what MASM 6 and wasm both accept without qualification: no STRUC, no macros,
; no conditional assembly, no data definitions. A field layout is therefore
; expressed as byte offsets and a record size, which is what both users
; actually index with anyway.
;
; The C view of the same contract is include\velocity9x\vbe_cache.h. The two
; files must agree numerically; check-tree.ps1 asserts that they do.

; ---------------------------------------------------------------------------
; Identity and versioning
; ---------------------------------------------------------------------------

; Private device id for INT 2Fh AX=1684h. Not allocated by anyone - no
; third-party registry exists to ask - so function 0 is a handshake and the
; 16-bit side refuses the entry point until it has seen the right answer. A
; collision then reads as a clean refusal instead of a call into a stranger.
V9XMINI_DEVICE_ID   EQU 4F9Ch

; Handshake reply. 'V9X9' little-endian.
V9XMINI_API_MAGIC   EQU 39583956h

; The contract versions this project has defined.
;
; v1 was the Stage-0 contract: controller information, one mode looked up by
; VBE number, and a status word. Its cache was seven hand-written mode numbers.
;
; v2 adds indexed enumeration of a bounded scan cache, the VBE 3 linear stride
; and colour fields, the packed record below, and EDID block 0 in register-only
; chunks. V9XMINI_API_VERSION is what both packaged binaries implement and
; advertise; Stage 1 made v2 an exact-match package-pair contract.
;
; v3 adds the Intel-only, read-only i9xx MMIO fingerprint capture. Other
; family images implement the function numbers as clean refusals, so the
; version remains one exact-match package contract across every family.
;
; v4 adds the Intel-only read-only Gen3 GTT snapshot hash and four-PTE chunks.
; v5 adds the bounded Intel ownership-event journal.
; v6 reserves the Intel-only Phase 4 staging, memory and execution calls.
;
; v7 adds the Intel-only read-only reserve hash. It is READ-ONLY and ships
; in the unarmed build behind the fingerprint guard rather than the
; executor guard, deliberately: the unarmed boot proves the hash path
; before any armed boot depends on it to report what the GPU wrote.
V9XMINI_API_V1      EQU 0001h
V9XMINI_API_V2      EQU 0002h
V9XMINI_API_V3      EQU 0003h
V9XMINI_API_V4      EQU 0004h
V9XMINI_API_V5      EQU 0005h
V9XMINI_API_V6      EQU 0006h
V9XMINI_API_V7      EQU 0007h
V9XMINI_API_VERSION EQU V9XMINI_API_V7

; ---------------------------------------------------------------------------
; Functions, in the client's AX
; ---------------------------------------------------------------------------
;
; Every function is bounds checked. The v1/v2 functions read locked data
; collected at mini-VDD initialisation. The Intel-only v3 capture maps the
; caller's freshly read PCI BAR0 and reads a fixed allowlist twice; it never
; writes card state. No function calls the BIOS or allocates. An unknown
; function returns AX=0.
;
; v1 functions. MODE_INFO is retained in v2 rather than replaced: the static
; LFB path looks its active mode up by VBE number, and that lookup must also
; reach the baseline rescue probes, which indexed enumeration deliberately
; does not expose.
; CONTROLLER gains two registers in v2, both from fixed VbeInfoBlock offsets
; and both carried for identification rather than for any decision:
;
;   EDX = Capabilities. Bit 0 is the switchable-DAC claim, bit 1 says the
;         controller is not VGA-compatible - which is the assumption every
;         text-mode restore and Safe Mode fallback in this driver rests on, so
;         a controller that denies it must at least be visible in diagnostics.
;   ESI = OemSoftwareRev, the BIOS's own revision number.
;
; The revision is there because across the DOS conformance corpus defects
; tracked the video BIOS revision rather than the chip - a BIOS swapped between
; two cards took its fault with it - and this driver has recorded chip identity
; and no BIOS identity at all. The OEM strings would say more, but they are far
; pointers into the controller block and need the same bounded staging copy the
; mode list gets; the revision needs nothing.
V9XMINI_FN_HANDSHAKE  EQU 0000h  ; out: AX=1, EBX=magic, ECX=contract version
V9XMINI_FN_CONTROLLER EQU 0001h  ; out: AX=valid, EBX=version, ECX=64K blocks,
                                 ;      v2 also EDX=capabilities, ESI=OEM rev
V9XMINI_FN_MODE_INFO  EQU 0002h  ; in: CX=VBE mode number
V9XMINI_FN_STATUS     EQU 0003h  ; out: what the init-time collection achieved

; v2 additions.
;
; MODE_AT and MODE_MASKS take a cache index in CX and return AX=0 for an index
; at or beyond the cached count, leaving every other register untouched. They
; enumerate list-derived records only; a rescue probe is reachable only through
; MODE_INFO.
;
;   MODE_AT   out: AX=1
;                  EBX = phys_base
;                  ECX = bytes_per_scan_line | (lin_bytes_per_scan_line << 16)
;                  EDX = width | (height << 16)
;                  ESI = storage_depth | (significant_depth << 16)
;                  EDI = mode_number | (attributes << 16)
;             The memory model and the record flags come from MODE_MASKS, which
;             a caller admitting a mode has to ask for anyway.
;
;   MODE_MASKS out: AX=1
;                  EBX = red_mask_size | (red_field_position << 8) |
;                        (green_mask_size << 16) | (green_field_position << 24)
;                  ECX = blue_mask_size | (blue_field_position << 8) |
;                        (rsvd_mask_size << 16) | (rsvd_field_position << 24)
;                  EDX = memory_model | (record flags << 16)
;
;   EDID_CHUNK in: CX = chunk index below V9X_VBE_EDID_CHUNKS for block 0,
;                  or V9X_VBE_EDID_CHUNKS up to V9X_VBE_EDID_CHUNKS +
;                  V9X_VBE_EDID_EXT_CHUNKS for block 1 (the first extension)
;              out: AX=1 and EBX/ECX/EDX/ESI = 16 bytes of that block, low
;                   byte of EBX first. AX=0 when no valid block was collected
;                   (block 1: when block 0 counts no extension or the read
;                   failed) or the index is out of range. No caller pointer
;                   crosses into the mini-VDD in either direction.
V9XMINI_FN_MODE_AT    EQU 0004h
V9XMINI_FN_MODE_MASKS EQU 0005h
V9XMINI_FN_EDID_CHUNK EQU 0006h

; The memory-type registers, reported and not interpreted.
;
; Tier-0 draws with the CPU into a framebuffer that is uncached wherever the
; BIOS left the PCI hole at the MTRR default type, and one variable range set
; to write-combining fixes that. Deciding whether it may be set is the most
; consequential decision in this driver - MTRRs are global CPU state and a
; wrong range puts WC on somebody else's memory - so ring 0 does none of it.
; It establishes what the CPU admits to, reads the registers, and reports.
; The rules live in host-tested C: src\common\mtrr.c, whose contract is
; include\velocity9x\mtrr.h.
;
; This is the same division as significant_depth in the packed record above,
; for a much larger stake.
;
;   MTRR_INFO   out: AX=1 when the flags below were established (always, on a
;                    CPU this driver can run on), 0 never.
;                    EBX = IA32_MTRRCAP, low 32 bits, or 0 if unreadable
;                    ECX = IA32_MTRR_DEF_TYPE, low 32 bits, or 0 if unreadable
;                    EDX = the V9X_MTRR_CPU_* flags
;                    ESI = variable-range pairs actually read
;
;   MTRR_RANGE  in:  CX = pair index below the count MTRR_INFO reported
;               out: AX=1, or 0 for an index at or beyond that count
;                    EBX = IA32_MTRR_PHYSBASEn, low 32 bits
;                    ECX = IA32_MTRR_PHYSMASKn, low 32 bits
;                    EDX = 1 when PHYSBASEn had a non-zero high dword - the
;                          range starts above 4 GiB and cannot reach anything
;                          a 32-bit driver maps. PHYSMASK's high dword is not
;                          reported: it is routinely non-zero on any CPU with
;                          more than 32 physical address bits.
V9XMINI_FN_MTRR_INFO  EQU 0007h
V9XMINI_FN_MTRR_RANGE EQU 0008h

; Stage B: install one write-combining pair the C policy planned
; (docs\plans\write-combining-stage-b.md). Ring 0 still decides nothing of
; where or how large; it refuses only what it can check without
; interpreting - and every refusal leaves the MSRs untouched.
;
;   MTRR_WRITE  in:  CX  = pair index
;                    EBX = PHYSBASEn low half: the range's base with type WC
;                          (01h) in bits 7:0, bits 11:8 clear
;                    EDX = PHYSMASKn low half: the mask with the valid bit
;                          (800h), bits 10:0 otherwise clear
;               out: AX=1 when written and read back equal; 0 when refused
;                    EBX = PHYSBASEn low half as read back (or as found)
;                    ECX = PHYSMASKn low half as read back (or as found)
;                    EDX = why, V9X_MTRR_WRITE_*: 0 written, 1 no MSR or
;                          MTRR, 2 index beyond the pairs read, 3 the pair
;                          is valid already, 4 not a WC base or a valid
;                          mask, 5 MTRRs off or the default not UC, 6 read
;                          back differs
;
; The high half of PHYSMASKn is the mask's bits above 4 GiB, set from the
; CPU's physical address width (CPUID 80000008h, else 36 bits with PAE or
; PSE-36, else 32) so the range does not repeat above 4 GiB. The sequence
; is the SDM's (vol. 3, 11.11.7.2), uniprocessor: interrupts off, CR0.CD
; on, WBINVD, CR4.PGE off (or CR3 reloaded), DEF_TYPE.E off, the pair,
; DEF_TYPE restored, WBINVD and CR3, CR0 and CR4 restored. The cached
; pair MTRR_RANGE reports is replaced by the read-back.
V9XMINI_FN_MTRR_WRITE EQU 0025h

; v3: Intel builds alone capture a fixed, read-only MMIO allowlist.
; I9XX_CAPTURE in: EBX = current PCI BAR0 physical base; out AX=1 on success.
; I9XX_DWORD in: CX = index; out EBX=first, ECX=second, EDX=offset,
; ESI=BAR0 provenance. Other family builds return AX=0.
V9XMINI_FN_I9XX_CAPTURE  EQU 0009h
V9XMINI_FN_I9XX_DWORD    EQU 000Ah
V9X_I9XX_SNAPSHOT_DWORDS EQU 20

; v4: map the 256-KiB Gen3 BAR3 GTT, hash two complete read passes, and expose
; four live PTEs per register-only query. The caller hashes the streamed dump
; as a third pass, so a changed table cannot be called stable. Other families
; return AX=0.
; GTT_CAPTURE in: EBX = current PCI BAR3 physical base; out AX=1 on success.
; GTT_INFO out: EBX=entry count, ECX=first FNV-1a, EDX=second FNV-1a,
;               ESI=BAR3 provenance.
; GTT_CHUNK in: CX=chunk index; out EBX/ECX/EDX/ESI=four consecutive PTEs.
V9XMINI_FN_I9XX_GTT_CAPTURE EQU 000Bh
V9XMINI_FN_I9XX_GTT_INFO    EQU 000Ch
V9XMINI_FN_I9XX_GTT_CHUNK   EQU 000Dh
V9X_I9XX_GTT_ENTRY_COUNT    EQU 65536
V9X_I9XX_GTT_CHUNK_DWORDS   EQU 4

; v5: bounded Phase 3 ownership-event journal. EVENT_CAPTURE records a
; twice-read MMIO ownership snapshot and two complete GTT hashes. DPMS calls
; use the same internal capture path at ring 0; the display driver drains all
; retained records to INTELEVT.TXT at its next lifecycle event.
V9XMINI_FN_I9XX_EVENT_CAPTURE EQU 000Eh
V9XMINI_FN_I9XX_EVENT_INFO    EQU 000Fh
V9XMINI_FN_I9XX_EVENT_DWORD   EQU 0010h
V9X_I9XX_EVENT_MAX            EQU 32
V9X_I9XX_EVENT_DWORDS         EQU 20
V9X_I9XX_EVENT_BYTES          EQU V9X_I9XX_EVENT_DWORDS * 4
V9X_I9XX_EVENT_COMPLETE       EQU 0001h
V9X_I9XX_EVENT_MMIO_STABLE    EQU 0002h
V9X_I9XX_EVENT_GTT_STABLE     EQU 0004h
V9X_I9XX_EVENT_RING_IDLE      EQU 0008h
V9X_I9XX_EVENT_RING_DISABLED  EQU 0010h
V9X_I9XX_EVENT_PGTBL_VALID    EQU 0020h
V9X_I9XX_EVENT_KIND_DPMS      EQU 0006h

; v6: the first-write sandbox. Calls exist in every family but return AX=0
; outside the Intel 27AE build. No caller pointer crosses this interface.
; RING_STAGE in: EBX=reserve physical, ECX=stream index, EDX=dword;
;            out AX=1 only after the bounded word is accepted.
; RING_MEMORY in: ECX=byte offset in the mapped 1-MiB reserve;
;             out AX=1, EBX=dword read from the physical mapping.
; RING_EXECUTE steps 20-24 are Phase 5, disjoint from Phase 4's 1-11 so a
; failure code names its phase with no cross-reference:
;   20 verify the staged stream against the generated table (ITS OWN STEP -
;      Phase 4 folded this into its programming step, which is why
;      S05Failure=12 said only "something in step 5" on 2026-09-14)
;   21 program START, HEAD and TAIL to the Phase 5 ring region and enable
;   22 submit the state block, the shader and the MI probe, and drain
;   23 submit the primitive and its vertices, and drain
;   24 tear the ring back down to zero
;
; 22 and 23 are separate submissions on purpose. A drain at 22 followed by a
; stall at 23 says the ring is alive and the state was accepted, and the
; PRIMITIVE is what hung - which one submission could not distinguish, and
; which is the difference between a diagnosis and a repeat trip.
;
; RING_EXECUTE in: EBX=full execution CRC, ECX=ordered step selector;
;              out AX=1 on a completed step, EBX=head/readback,
;              ECX=tail/readback, EDX=elapsed ms, ESI=poll count.
; RING_STAGE in: ESI = the phase being staged, 4 or 5. Pinned by the caller's
; thunk rather than passed as an argument, so a caller cannot select the wrong
; phase by getting a parameter wrong. Neither value means refusal.
;
; Two phases, TWO TABLES, TWO COUNTERS and two disjoint ring regions, so a
; Phase 4 dword cannot be staged into a Phase 5 slot and the two streams cannot
; overlap in the ring even if a counter were wrong.
;
; RING_STAGE out: EBX = refusal reason, 0 on success. 1 physical, 2 MMIO base,
; 3 no Phase 1 capture, 4 out-of-order index for THIS phase, 5 index past THIS
; phase's table, 6 value not in the reviewed stream, 7 _MapPhysToLinear refused
; the reserve, 8 no mapping at write time, 10 the store did not read back
; (non-fatal: the bytes the GPU fetches go through GMADR), 11 the phase in ESI
; was neither 4 nor 5, or Phase 5 staging is compiled out.
V9XMINI_FN_I9XX_RING_STAGE   EQU 0011h
V9XMINI_FN_I9XX_RING_MEMORY  EQU 0012h
V9XMINI_FN_I9XX_RING_EXECUTE EQU 0013h
; RING_DIAG in: CX=0..6 exact error/instruction offset index,
;               7=RING_CTL, 8=RING_START;
;           out AX=1 and EBX=value. It is read-only even in no-write builds.
V9XMINI_FN_I9XX_RING_DIAG   EQU 0014h

; RING_HASH hashes a bounded dword range of the reserve, READ-ONLY, and
; returns TWO independent passes over the same bytes. Both are returned
; rather than compared here, for the same reason the GTT capture returns
; hash A and hash B: an unstable read must be visible to the caller as two
; different numbers, not hidden behind one boolean.
;
; It maps the reserve itself and never writes it, so it works in a build
; with no executor at all. That is the point - the unarmed boot proves the
; hash path before an armed boot relies on it to report the triangle.
;
; in:  EBX = byte offset within the reserve, dword aligned
;      ECX = dword count
; out: AX  = 1 on success, 0 on refusal
;      EBX = hash pass A, ECX = hash pass B (valid only when AX=1)
;      EDX = refusal reason, 0 on success
;
; Refusals, each its own number so a capture names the bound it hit:
;   1 no Phase 1 fingerprint capture, so the device is unidentified
;   2 offset not dword aligned
;   3 dword count is zero
;   4 count above the per-call bound
;   5 offset + length wrapped (checked on carry, not a signed compare)
;   6 range extends past the reserve
;   7 _MapPhysToLinear refused the reserve
V9XMINI_FN_I9XX_RING_HASH   EQU 0015h

; Execute one Phase 6 SCENE step. Separate from RING_EXECUTE rather than a
; flag on it, because it carries an argument that verb has no room for and no
; use for: the scene index. A verb that ignored an argument on two of its
; three paths would be one refusal code away from executing the wrong scene.
;
; The mini-VDD checks that the scene asked for is the scene that was staged,
; that it was staged in full, and that the CRC is the one generated for THAT
; scene. Every bound - the stream length, the primitive boundary - comes from
; the generated directories in i9xx3d.inc, never from a literal here.
;
; in:  EBX = the scene stream CRC the caller believes it staged
;      ECX = step, 32-36 (verify, program, probe, draw, tear down)
;      EDX = scene index, below V9X_I9XX_SCENE_COUNT
; out: AX  = 1 on success, 0 on refusal
;      EBX = head, ECX = tail, EDX = elapsed ms, ESI = polls,
;      EDI = failure code - the same shape RING_EXECUTE returns, which is
;      what V9xMini_I9xx_Ring_Execute leaves in them and NOT the order a
;      reading of the failure-first prose would suggest.
;
; Refusal codes shared with RING_EXECUTE, plus:
;   30 scene index at or above the scene count
;   31 the scene asked for is not the scene that was staged
V9XMINI_FN_I9XX_SCENE_EXECUTE EQU 0016h

; Publish the linear addresses of the two Intel BARs the 32-bit HAL needs.
;
; Out: AX=1 on success, EBX=BAR0 linear, ECX=BAR3 linear. AX=0 when either
; mapping is absent, and both outputs are then zero.
;
; WHY THIS EXISTS, and why it is not a submission verb. The 32-bit HAL already
; writes graphics memory directly through fb.linear_base - blt_cpu.c and
; d3d_soft.c do it for pixels - and the ring lives in the reserve at the top of
; that same mapping, so the HAL can write the ring itself. A verb that copied
; dwords into the ring would be a ring transition per submission for something
; the caller can already do.
;
; What the HAL cannot reach is BAR0. The ViRGE's control window is inside the
; framebuffer BAR at a fixed offset, so its engine derives one base from the
; other; Gen3's registers are in a separate BAR that nothing has mapped for
; ring-3 use. This verb hands over what is already mapped here rather than
; mapping it twice.
;
; It maps nothing itself. Both windows are mapped by the capture and GTT paths
; that already exist, and a verb that mapped on demand would put a
; _MapPhysToLinear on a path that runs while an application is drawing.
V9XMINI_FN_I9XX_ENGINE_MAP  EQU 0017h

; Bring the ring up for runtime submission, and say where it is.
;
; In: EBX = GMADR (BAR2) physical base, freshly read from PCI config by the
; display driver; 256 MiB aligned and neither mapped register window, or the
; call is refused before any store. ECX = the reserve's offset into the
; aperture, where the ring starts: page aligned, the reserve below 64 MiB,
; and equal to the offset of any window already mapped, or refused before
; any store. Out: AX=1, EBX=ring linear, ECX=ring bytes. AX=0 leaves both
; zero.
;
; Both inputs were added within v7. A mini-VDD from before EBX maps the
; netbook's D0000000, and one from before ECX starts the ring at the
; generated 6B0000h; each is the right answer on the netbook and only there.
; The two binaries ship as one package.
;
; The ring's ADDRESS lives here and is not derivable by the caller. The 32-bit
; HAL tried to compute it from fb.vram_bytes and got it a megabyte low -
; vram_bytes has already had the reserve taken off, so running it through the
; sandbox calculator subtracted a second one and pointed the ring into the
; DirectDraw heap. Only this side knows the true size of video memory and owns
; the mapping, so only this side may answer.
;
; It also ENABLES the ring, which the armed path does and a runtime boot
; otherwise never would: TAIL would advance a pointer the hardware is not
; reading, the head would never follow, and the only symptom would be every
; draw timing out.
V9XMINI_FN_I9XX_RING_OPEN   EQU 0018h

; Move TAIL to ECX and wait for HEAD to reach it. Out: AX=1 on completion.
;
; The one card-state store on the runtime path, kept here with every other
; Intel register write rather than in the HAL, so the set of things that can
; move this engine stays enumerable in one file.
V9XMINI_FN_I9XX_RING_SUBMIT EQU 0019h

; ATI Rage Mobility-M or Rage IIC: map the MMIO register BAR (BAR2) and say
; where.
;
; In: EBX = BAR2 physical base, freshly read from PCI config by the display
; driver. Out: AX=1, EBX = linear address of the 4 KiB window, whose block 0
; begins at +400h. AX=0 leaves EBX zero.
;
; Maps once and refuses a moved BAR, as the Intel capture does, so no call
; can leak a second permanent mapping. The window is handed over only after
; CONFIG_CHIP_ID read through it names 4C4Dh or 4757h: a caller never receives an
; address that is not this chip's register file. The display driver asks at
; Enable and at DirectDraw setup, never while an application draws. Only the
; ati family image implements it; every other image refuses cleanly.
V9XMINI_FN_ATI_MMIO_MAP     EQU 001Ah

; SiS 6326: map the 64 KiB MMIO register window (BAR1) and say where.
;
; In: EBX = BAR1 physical base, freshly read from PCI config by the display
; driver. Out: AX=1, EBX = linear address of the window, whose 2D engine
; block begins at +8280h. AX=0 leaves EBX zero.
;
; Maps once and refuses a moved BAR, as the ATI map does. The window is
; handed over only after the engine status dword (+82A8h) read through it is
; not all ones - a BAR whose decode is off (SRB D[6:5] not 11) reads that
; way. The display driver enables the decode and proves the chip's identity
; through the SR05 unlock read-back before it asks. Only the sis family image
; implements it; every other image refuses cleanly.
V9XMINI_FN_SIS_MMIO_MAP     EQU 001Bh

; Matrox MGA-2064W / MGA-2164W: map the 16 KiB control aperture (MGABASE1:
; BAR0 on the 2064W, BAR1 on the 2164W) and say where.
;
; In: EBX = that BAR's physical base, freshly read from PCI config by the
; display driver. Out: AX=1, EBX = linear address of the window, whose drawing
; registers begin at +1C00h. AX=0 leaves EBX zero.
;
; Maps once and refuses a moved BAR, as the SiS map does. The window is
; handed over only after STATUS (+1E14h) read through it is not all ones,
; which is what an aperture that does not decode returns. Only the matrox
; family image implements it; every other image refuses cleanly.
V9XMINI_FN_MGA_MMIO_MAP     EQU 001Ch

; 3dfx VSA-100: map BAR0's engine registers and say where.
;
; In: EBX = BAR0's physical base, freshly read from PCI config by the display
; driver. Out: AX=1, EBX = linear address of a window from the 2D block
; (BAR0 + 100000h), whose offset 0 aliases the status register, through the
; 3D block 1 MiB further on to the end of TMU0's registers: 101000h bytes.
; AX=0 leaves EBX zero.
;
; Maps once and refuses a moved BAR, as the SiS and Matrox maps do. The window
; is handed over only after status read through it is not all ones, which is
; what a BAR whose decode is off returns. The display driver has matched the
; chip's PCI identity and read its memory straps through BAR2 before it asks.
; Only the 3dfx family image implements it; every other image refuses cleanly.
V9XMINI_FN_TDFX_MMIO_MAP    EQU 001Dh

; 3dfx VSA-100: map BAR0's first 32 MiB for Glide and say where.
;
; In: EBX = BAR0's physical base. Out: AX=1, EBX = linear address of BAR0 +
; 0: the init, command-FIFO, 2D, 3D and texture registers and the 3D LFB
; window at +1000000h (Napalm spec section 4), which 3dfx's Glide addresses
; directly from ring 3 in the game's process through EXT_HWC GETLINEARADDR
; (docs\specifications\vsa100-ext-hwc.md). AX=0 leaves EBX zero.
;
; Maps once and refuses a moved BAR; withholds a window whose status (+0)
; reads all ones. Only the 3dfx family image implements it.
V9XMINI_FN_TDFX_BAR0_MAP    EQU 001Eh

; 3dfx VSA-100: map BAR1's first 32 MiB, the framebuffer from its first byte,
; for Glide and say where.
;
; In: EBX = BAR1's physical base. Out: AX=1, EBX = linear address of BAR1 +
; 0. The driver's own mapping starts at the desktop, which sits above the
; memory Glide is given
; (docs\issues\2026-10-12-glide-cmdfifo-overlaps-the-desktop.md), so Glide's
; GETLINEARADDR needs this one. AX=0 leaves EBX zero.
;
; Maps once and refuses a moved BAR or one not 128 MiB aligned (BAR1 is
; 128 MiB on every measured VSA-100 board). No decode check: the first word
; is video memory, any value is valid. Only the 3dfx family image implements
; it.
V9XMINI_FN_TDFX_BAR1_MAP    EQU 001Fh

; Intel Haswell (Gen7.5): open the BCS ring for DirectDraw blits and the RCS
; ring for Direct3D (Phase F2 of docs\plans\intel-haswell-direct3d.md).
;
; In: EBX = GTTMMADR (BAR0) physical, ECX = GMADR (BAR2) physical, EDX =
; BDSM, all freshly read from PCI config by the display driver, ESI =
; the reserve's aperture offset, 64 KB-aligned and non-zero, which the
; display driver places (docs\plans\intel-haswell-heap-beyond-16-mib.md; it
; was a fixed 1800000h), and EDI = the chip, V9X_HSW_CHIP_*: 0 Haswell,
; 1 Ivy Bridge, which takes Ivy Bridge's MT forcewake the way i915 does
; (docs\decisions\2026-10-21-ivybridge-gt-forcewake.md): FORCEWAKE cleared,
; every MT thread bit cleared, the acknowledge awaited clear - so an
; acknowledge the BIOS left set is not refusal 5 there - then bit 0 set and
; GT thread status awaited C0. Its release sets bit 0 again when it was
; acknowledged at the open, leaving the GT as the BIOS left it. 2 Sandy
; Bridge takes the same reset, set and wait on i915's Gen6 pair, FORCEWAKE
; A18Ch and FORCEWAKE_ACK 130090h
; (docs\decisions\2026-11-19-sandybridge-read-only-mmio.md). An open ring at another offset is closed and the
; rings reopened at this one. Phase B1's measured sequence
; (docs\decisions\2026-10-17-haswell-phase-b1-bcs-ring.md): map the MMIO
; and GTT halves of GTTMMADR and the reserve at GMADR + ESI (128 KB: BCS
; ring, status, RCS ring at +2000h, render state; see
; velocity9x\intel_hsw.h), check all 32 PTEs map BDSM + offset, check a CPU
; write through the aperture reads back, zero the reserve, take forcewake,
; program BCS (HEAD/TAIL 0, START = reserve, CTL = 4 KB + enable) and RCS the
; same at reserve + 2000h, and read both back. Reuse needs both rings on.
; Out: AX=1, EBX = MMIO linear, ECX = reserve linear (status page at +1000h),
; EDX = 0, or 10h when an open ring of ours was found and reused. AX=0 leaves
; EBX/ECX zero and EDX the refusal: 1 bad input, 2 map, 3 PTE, 4 CPU path,
; 5 forcewake already held (Ivy Bridge: its acknowledge never cleared after
; the reset), 6 forcewake not acknowledged, 7 ring already on,
; 8 ring readback (either ring). Every refusal after forcewake was taken
; releases it. Only the intel-gma family image implements it.
V9XMINI_FN_HSW_ENGINE_OPEN  EQU 0020h
V9X_HSW_CHIP_HASWELL        EQU 0
V9X_HSW_CHIP_IVYBRIDGE      EQU 1
V9X_HSW_CHIP_SANDYBRIDGE    EQU 2

; Intel Haswell: close what HSW_ENGINE_OPEN opened - BCS and RCS CTL 0, HEAD,
; TAIL, START 0, forcewake released. No input. Out: AX=1 if a ring was open, AX=0
; if there was nothing to close. Only the intel-gma family image implements
; it.
V9XMINI_FN_HSW_ENGINE_CLOSE EQU 0021h

; Intel Haswell: read MMIO 1082C0h, the register the Linux i915 driver calls
; GEN6_STOLEN_RESERVED, which names the protected top of stolen memory
; (docs\decisions\2026-10-20-haswell-stolen-layout.md). Read-only; maps the
; MMIO half of GTTMMADR as HSW_ENGINE_OPEN does and shares its mapping.
; In: EBX = GTTMMADR physical. Out: AX=1, EBX = the register; AX=0, EBX=0
; for a bad base or a failed mapping. Only the intel-gma family image
; implements it.
V9XMINI_FN_HSW_STOLEN_RESERVED EQU 0022h

; Intel Haswell: the render clock request (docs\decisions\2026-11-14-
; haswell-render-clock-400mhz.md). Only while HSW_ENGINE_OPEN's engine is
; open on a Haswell, Ivy Bridge or Sandy Bridge chip, so forcewake is held
; and the GT takes the write. In: EBX = the RPNSWREQ value, bits 31:24 only
; (Ivy Bridge and Sandy Bridge 31:25), or 0 to read only. A request is
; written to A008h, then RPSTAT1's actual clock (13:7; Ivy Bridge and Sandy
; Bridge 14:8) is polled, bounded, until it equals the request. The value
; is the display driver's to choose (intel_hsw.h); nothing here interprets
; the cap.
; Out: AX=1 read, or written and granted; AX=2 written and not granted
; within the bound; EBX = RP_STATE_CAP (145998h), ECX = RPNSWREQ, EDX =
; RPSTAT1, each read after the write. AX=0, EBX=ECX=EDX=0: no engine open,
; none of the three chips, or low request bits set; nothing written.
; Addresses and fields are i915's. Only the intel-gma family image
; implements it.
V9XMINI_FN_HSW_RPS          EQU 0030h

; Intel Haswell: pipe A's source size to the mode's, when the VBIOS left the
; panel fitter scaling a full-size source (docs\issues\2026-11-18-haswell-
; vga-1080p-pipe-source-left-at-native.md). Measured on the i5-4570 after a
; boot with no monitor: 1920x1080 timing, PF_CTL_A on, and PIPE_SRCSZ_A at
; 1920x1080 under a 1024-pixel plane, so every line fetched one row and most
; of the next. With the source at the mode's size the fitter scales it to
; its window, which is how i915 drives a fitter (PIPESRC = the mode).
; Only while HSW_ENGINE_OPEN's engine is open on a Haswell chip.
; In:  EBX = the PIPE_SRCSZ word for the mode: (width - 1) << 16 |
;      (height - 1).
; Out: AX=1 written; AX=2 the fitter is off, nothing written; AX=3 the
;      source already matched; AX=0 refused (no engine, not Haswell, or the
;      request is larger than the pipe's active area), nothing written.
;      EBX = PIPE_SRCSZ_A as found, ECX = PF_CTL_A, EDX = PIPE_HTOTAL_A,
;      all read before any write (0 when refused for no engine).
; Addresses are i915's for PF_CTL_A; the pipe registers are the PRM's.
V9XMINI_FN_HSW_PIPE_SOURCE  EQU 0033h

; The palette through VBE 4F09h, for a controller whose 4F00h capabilities
; say it is not VGA compatible (bit 1). VBE 3.0 sends palette loads for such
; a controller through 4F09h; the VGA DAC ports need not reach the palette
; the screen uses. Measured: the Matrox Millennium P650's BIOS loads its own
; LUT registers in VBE modes and leaves ports 3C8h/3C9h on a table the
; extended modes never scan (docs\decisions\2026-11-18-p650-vbe-palette-
; and-stride.md).
;
; 4F09h takes its table in ES:DI, which only nested V86 execution can hand
; the BIOS, so the entries are staged in the init-time V86 scratch first.
; No caller pointer crosses: four entries travel in registers per call.
;
;   VBE_PAL_STAGE in:  CX = first scratch slot, at most
;                           V9X_VBE_PAL_SLOTS - 4
;                      EBX, EDX, ESI, EDI = four entries in 4F09h's
;                           layout: blue, green, red, 0 from the low byte,
;                           6 bits a channel
;                 out: AX=1; AX=0 for a slot out of range or no scratch,
;                      nothing written
;   VBE_PAL_LOAD  in:  CX = entries to load from slot 0, 1 to
;                           V9X_VBE_PAL_SLOTS; DX = first palette index
;                 out: AX=1 when 4F09h answered 004Fh, AX=2 when it
;                      answered anything else (EBX = the reply), AX=0 for
;                      a bad count or no scratch, nothing called
V9XMINI_FN_VBE_PAL_STAGE    EQU 0031h
V9XMINI_FN_VBE_PAL_LOAD     EQU 0032h
; The scratch is 512 bytes: 128 four-byte entries.
V9X_VBE_PAL_SLOTS           EQU 128

; ATI Rage 128: map the 16 KiB register BAR (BAR2) and say where.
;
; In: EBX = BAR2's physical base, freshly read from PCI config by the display
; driver. Out: AX=1, EBX = linear address of the window; AX=0 leaves EBX zero.
;
; Maps once and refuses a moved BAR, as the other maps do. The window is
; handed over only when the register file's read-only copy of configuration
; space at 0F00h names vendor 1002h, which a BAR whose decode is off, or one
; that belongs to something else, does not. The display driver has matched
; the chip's PCI identity before it asks. Only the ati family image
; implements it (docs\decisions\2026-10-22-rage128-register-probe.md).
V9XMINI_FN_R128_MMIO_MAP    EQU 0023h

; ATI Rage 128: the CCE ring's pages in the chipset's AGP aperture.
;
; No input. Out: AX=1, EBX = the pages' linear address, ECX = their bus
; address in the aperture, EDX = the reservation's bytes: the 64 KiB ring,
; a page behind it for the wrap mirror, then the vertex area
; (include\velocity9x\r128_ring.h); AX=0 with all three zero when the VMM's
; GART services refuse, as they do with no AGP chipset driver.
;
; Reserves and commits once a boot (_GARTReserve write-combined, _GARTCommit)
; and returns the same pages after; they are never released, since the card
; may hold their address. Interprets nothing: the display side decides
; whether the card can use them (include\velocity9x\r128_ring.h,
; docs\decisions\2026-10-23-rage128-cce-ring-agp-fetches-but-wrong-
; data.md). Only the ati family image implements it.
V9XMINI_FN_R128_AGP_RING    EQU 0024h

; AMD Evergreen (Radeon HD 5450, Cedar): map the 128 KiB register BAR
; (BAR2) and the async DMA engine's ring window, and say where.
;
; In: EBX = BAR2's physical base, ECX = BAR0's, both freshly read from PCI
; config by the display driver with their high halves checked zero. Out:
; AX=1, EBX = linear address of the register window, ECX = linear address
; of the ring window, EDX = its bytes; AX=0 leaves all three zero.
;
; The ring window is BAR0 + 0F000000h, 64 KiB: VRAM 240 MiB in, past the
; 16 MiB the driver maps for the heap, where the DMA write probe ran
; (docs\decisions\2026-10-26-cedar-dma-write-probe.md). It is mapped only
; when BAR0 is 256 MiB aligned and CONFIG_MEMSIZE (5428h, MiB) reads
; between 256 and 4096 through the register window, or, as the R6xx HD 2600
; XT and the HD 6250 keep it in bytes, between 256 MiB and 1 GiB, so the
; window is VRAM
; behind this card's BAR. Maps once and refuses moved BARs. Interprets
; nothing else; only the ati family image implements it.
;
; On a refusal, EDX says which check refused (1 BAR2's range or alignment,
; 2 BAR0's, 3 a BAR moved since the first map, 4 the register map failed,
; 5 CONFIG_MEMSIZE out of range, 6 the ring map failed) and ECX holds the
; value it refused.
;
; 0026h, not 0025h: MTRR_WRITE, defined near the top of this file, holds
; 0025h, and the dispatcher tests it first. The first build of this call
; used 0025h and every call landed in MTRR_WRITE, which refused it (pair 0
; already valid) and wrote no MSR (M-BXMFA8 boots 4-6, 2026-10-26).
V9XMINI_FN_EG_MAP           EQU 0026h

; AMD Carrizo (Radeon R7E, GCN 3): map the 256 KiB register BAR (BAR5) and
; the SDMA engine's ring window, and say where. EG_MAP's contract with
; three differences: the register BAR is BAR5, a 32-bit BAR 256 KiB
; aligned; the window behind BAR0 is the carve-out's, 512 MiB on M-XP7053
; (docs\decisions\2026-10-28-carrizo-register-probe.md), where the SDMA
; write probe ran (docs\decisions\2026-10-28-carrizo-sdma-write-probe.md);
; and it is 4 MiB, so a later 3D engine can share it.
;
; In: EBX = BAR5's physical base, ECX = BAR0's. Out: AX=1, EBX = linear
; address of the register window, ECX = linear address of the ring window,
; EDX = its bytes; AX=0 leaves EBX zero, EDX the reason (1 BAR5's range or
; alignment, 2 BAR0's, 3 a BAR moved since the first map, 4 the register
; map failed, 5 CONFIG_MEMSIZE out of 256..16384, 6 the window map failed)
; and ECX the value refused. Only the ati family image implements it.
V9XMINI_FN_VI_MAP           EQU 0029h

; AMD Cezanne (GC 9.3, SoC15): VI_MAP's contract over a 512 KiB register
; BAR. The PSP's mailboxes (MP0 C2PMSG_64-81, 58200h-58244h) and the SMU's
; driver mailbox (58A08h-58A68h) lie above the 256 KiB VI_MAP maps
; (docs\plans\ati-cezanne-engine-integration.md, Phase 2). BAR5 is 32-bit
; and 512 KiB aligned (F0600000h on M-VEYK4N); the window behind BAR0 is
; VI_MAP's, 4 MiB at BAR0 + 240 MiB. The identity check reads NBIO's
; RCC_CONFIG_MEMSIZE at 378Ch, in MiB (200h on M-VEYK4N,
; docs\decisions\2026-12-06-cezanne-register-probe.md), not 5428h.
;
; In: EBX = BAR5's physical base, ECX = BAR0's. Out: AX=1, EBX = linear
; address of the register window, ECX = linear address of the ring window,
; EDX = its bytes; AX=0 leaves EBX zero, EDX the reason (1 BAR5's range or
; alignment, 2 BAR0's, 3 a BAR moved since the first map, 4 the register
; map failed, 5 RCC_CONFIG_MEMSIZE out of 256..16384, 6 the window map
; failed) and ECX the value refused. Only the ati family image implements
; it. 0034h: the next number no other call uses.
V9XMINI_FN_SOC15_MAP        EQU 0034h

; VMware SVGA3D (docs\plans\vm-family.md, Phase 5): guest RAM for the
; guest-backed objects - the object tables and every memory object - as one
; fixed, zeroed, physically contiguous block below 4 GiB. Frame buffer
; memory cannot back them (docs\decisions\2026-12-15-vm-3d-surfaces-live-in-
; ram.md).
;
; In: EBX = bytes wanted, a multiple of 4 KiB up to 64 MiB; or 0 to ask how
; much memory there is. Out, for a size: AX=1, EBX = linear address, ECX =
; physical address, EDX = its bytes; AX=0 with the rest 0 when Windows has
; no such block or the size is refused. Out, for 0: AX=1, EBX = ECX = 0,
; EDX = the machine's physical pages.
;
; Allocates once and never frees: the host is told of these pages and may
; still write one. A later call returns the same block whatever size it
; asks for. How much to ask for, and whether the host has 3D at all, is the
; display driver's. Only the vm family image implements it.
V9XMINI_FN_VM_POOL          EQU 0035h

; NVIDIA RIVA 128 (NV3): map BAR0, the 16 MiB register window, for the 2D
; engine (Phase 4 of docs\plans\nvidia-riva128.md).
;
; In: EBX = BAR0's physical base. Out: AX=1, EBX = linear address of BAR0 +
; 0: PMC, PFIFO, PGRAPH and the USER channel area at + 800000h. AX=0 leaves
; EBX zero.
;
; Maps once and refuses a moved BAR or one not 16 MiB aligned. The window is
; handed over only if PMC_BOOT_0 (+0) names chip 3 in bits 19:16 (envytools
; pmc.rst; 00030122h on M-7V636C), so a window that decodes something else
; is never used. Only the nvidia family image implements it.
;
; Since 2026-11-14 it also serves the GT218 (GeForce 210), whose BAR0 is
; the same 16 MiB: the window is handed over as well when PMC_BOOT_0 names
; chipset A8h in bits 28:20 (0A8280B1h on M-BXMFA8). The name stays NV3's.
; Later chipsets are in loader.asm's V9X_NV50_BOOT_CHIPSET_* list.
V9XMINI_FN_NV3_MMIO_MAP     EQU 002Ah

; NVIDIA GeForce RTX 3080 (GA102): what its 3D start-up needs from ring 0
; (Step 4 of docs\plans\nvidia-ga102-3d.md). Call V9XMINI_FN_NV3_MMIO_MAP
; first.
;
; In: EBX = BAR1's physical base, the framebuffer's. Out: AX=1, EBX = linear
; address of BAR1 + 128 MiB, 16 MiB of it; ECX = linear address of one
; block of RAM, V9X_GA102_BUFFER_BYTES of velocity9x\ga102_start.h, fixed,
; contiguous and zeroed when made, whose page at 60 KiB starts with that header's
; magic and the block's physical address. AX=0 leaves both zero.
;
; Nothing of the card is touched. Both are made once and kept until Windows
; ends, so that page is where the 32-bit HAL keeps what must outlast it.
; Only the nvidia family image implements it, and only once the window above
; has named chipset 172h.
V9XMINI_FN_GA102_3D_MAP     EQU 0036h

; NVIDIA GeForce RTX 3080 (GA102): where a block of locked system memory
; lies, so the graphics engine can be shown it. In a copied or converted
; mode DirectDraw's surfaces are in such a block, whose pages are not
; contiguous (velocity9x\convert16.h).
;
; In: EBX = the block's page-aligned linear address, ECX = its pages, at
; most 10000h. Out: AX=1, and in the buffer of the function above: the pages'
; page table entries, a dword each, from +10000h (the VMM's own copy,
; _CopyPageTable), and in the record at 60 KiB the linear address and the
; count (velocity9x\ga102_start.h, V9X_GA102_RECORD_AT_PAGES_*). A serial
; there moves at every call. AX=0 leaves the count zero.
;
; The caller has locked the block; whether each page is present is the
; reader's to check. Only the nvidia family image implements it.
V9XMINI_FN_GA102_PAGES      EQU 0037h

; Readable memory in front of DirectDraw's own mapping of video memory, for a
; program that reads just above a picture at offset 0
; (docs\issues\2027-01-01-nfs-porsche-reads-above-the-back-buffer.md).
;
; DirectDraw makes that mapping in shared address space once the driver has
; described its video memory, in the first free range that holds it. Called
; before that, this puts 64 KiB of zeroed memory at the start of the range,
; so that the mapping begins right behind it. Nothing promises that: where it
; lands elsewhere, all is as it was without the call.
;
; In: nothing. Out: AX=1, EBX = the memory's linear address; AX=0 leaves EBX
; zero. Called again it moves the memory, unless a mapping stands behind it.
V9XMINI_FN_HEADROOM         EQU 0038h

; ATI Radeon X1200 IGP (RS690): map the 64 KiB register BAR (BAR2) for the
; 2D engine (Phase 3 of docs\plans\ati-rs690-x1200.md).
;
; In: EBX = BAR2's physical base, read from PCI config by the display
; driver with its high half checked zero. Out: AX=1, EBX = linear address
; of the window. AX=0 leaves EBX zero.
;
; Maps once and refuses a moved BAR or one not 64 KiB aligned. The RS690
; keeps no configuration copy at 0F00h, unlike the Rage 128, so the window
; is handed over only when CONFIG_MEMSIZE (00F8h, bytes) reads non-zero and
; at most 512 MiB, which a window that decodes nothing (all ones) does not
; (docs\decisions\2026-11-04-rs690-register-probe.md). Only the ati family
; image implements it.
V9XMINI_FN_RS690_MMIO_MAP   EQU 002Bh

; Intel Gen3 texture pool: system RAM mapped through the GTT above the
; stolen run (docs\plans\intel-gen3-system-memory-textures.md, Phase 3
; design; gate docs\decisions\2026-11-12-intel-gen3-texture-pool-
; decisions.md). The mini-VDD allocates the pages and writes the PTEs; the
; display driver decides, with src\common\i9xx_pool.c, whether it may.
; Gen3 GTT in BAR3 only, after GTT_CAPTURE, and only on 8086:27AE while the
; gate is netbook-only. Only the intel-gma image implements them.
;
; POOL_INFO: out AX=1, EBX = physical pages (_GetDemandPageInfo
;   DIPhys_Count), ECX = state (0 none, 1 allocated, 2 mapped), EDX = the
;   pages asked for last, the pool's own once the state is not 0, ESI = PTEs
;   that failed to read back.
; POOL_ALLOC in: EBX = first entry, ECX = page count (at most 8192). Refuses
;   unless the state is 0, the entries lie in the GTT and all hold one
;   value (not asked of Haswell, the G33 or Pineview, whose BIOS may leave
;   them unset). Allocates fixed, zeroed pages and copies their page table. Out
;   AX=1, or AX=0 and EDX = reason: 1 state, 2 no GTT, 3 device, 4 bounds,
;   5 entries differ, 6 allocation, 7 page table.
; POOL_CHUNK in: CX = chunk; out EBX/ECX/EDX/ESI = four page-table entries
;   (frame | VMM bits; bit 0 present).
; POOL_MAP in: EBX = V9X_I9XX_POOL_ACCEPT to map, anything else to release
;   the pages; ECX = BSM, EDX = stolen bytes, for the mini-VDD's own check
;   that every page is present and outside stolen memory. Mapping: WBINVD,
;   one PTE per page in page-table order, every PTE read back; on any
;   mismatch the saved PTE is restored and the pages freed. Out AX=1 when
;   mapped (or released), AX=0 and EDX = reason: 1 state, 2 page refused,
;   3 read back; ESI = page index or mismatch count.
V9XMINI_FN_I9XX_POOL_INFO   EQU 002Ch
V9XMINI_FN_I9XX_POOL_ALLOC  EQU 002Dh
V9XMINI_FN_I9XX_POOL_CHUNK  EQU 002Eh
V9XMINI_FN_I9XX_POOL_MAP    EQU 002Fh
V9X_I9XX_POOL_ACCEPT        EQU 4C4F4F50h  ; "POOL"
V9X_I9XX_POOL_PAGE_MAX      EQU 8192

; Write-combining through the page attribute table, for a machine whose BIOS
; leaves no MTRR pair to give (include\velocity9x\pat.h,
; docs\decisions\2026-10-28-haswell-pat-write-combining.md). The C policy
; decides; ring 0 reports, re-checks what it can without interpreting, and
; acts. Only the intel-gma family image implements either call; elsewhere
; both answer AX=0.
;
;   PAT_INFO    out: AX=1 when the CPU has CPUID, MSRs and the PAT, else 0
;                    EBX = IA32_PAT low dword, ECX = high dword (0 on AX=0)
;                    EDX = the V9X_PAT_CPU_* flags
;
;   PAT_COVER   in:  EBX = linear base, ECX = bytes, both page multiples
;                    ESI = IA32_PAT high dword the plan was made from
;                    EDI = the high dword to set: ESI with entry 4 (bits
;                          7:0) = 01h, WC, and nothing else changed
;               out: AX=1 when every page of the range selects entry 4 and
;                    entry 4 reads WC; 0 when refused, with nothing changed
;                    EBX = pages whose entry changed (0 when all already did)
;                    ECX = IA32_PAT high dword as last read
;                    EDX = why: 0 done, 1 no CPUID, MSR or PAT, 2 range not
;                          whole pages, below 2 GiB or past 4 GiB, 3 entry 4
;                          neither as planned nor WC, 4 page directory not
;                          mapped, 5 no self-reference in it or the window
;                          disagrees with _CopyPageTable, 6 a page not
;                          present, 7 a 4 MiB page, 8 PAT read back differs,
;                          9 the request changes more than entry 4 to WC
;
; Each page's PTE gets PAT (bit 7) set and PCD and PWT clear, and the TLB is
; flushed once with interrupts off. The MSR write is the SDM's sequence for a
; PAT change (vol. 3, 11.12.4 and 11.11.8), uniprocessor.
V9XMINI_FN_PAT_INFO         EQU 0027h
V9XMINI_FN_PAT_COVER        EQU 0028h

; A Win32 DeviceIoControl on \\.\V9XMINI, for DirectDraw's own mapping of the
; aperture, which exists only once a program has made a DirectDraw object
; (include\velocity9x\heap_alias.h). Codes 1 and 2 are the trace build's.
;
;   DIOC_ALIAS  in:  a linear base and a byte count, both page multiples
;               out: why, pages of the range that map memory PAT_COVER has
;                    covered, and how many of those changed. Why is as
;                    PAT_COVER's, and V9X_PAT_DIOC_NO_COVER when PAT_COVER
;                    has covered nothing
;
; Only the pages that map that memory are changed. The rest of the range,
; absent pages among them, is left as it is, whatever was asked for.
V9X_PAT_DIOC_ALIAS    EQU 0003h
V9X_PAT_DIOC_NO_COVER EQU 000Ah

; What the CPU admits to for the PAT. Shared with include\velocity9x\pat.h;
; check-tree.ps1 asserts the two agree.
V9X_PAT_CPU_CPUID     EQU 0001h
V9X_PAT_CPU_MSR       EQU 0002h
V9X_PAT_CPU_PAT       EQU 0004h

; What the CPU admits to, established in this order because each flag is the
; licence to look for the next: CPUID is an invalid opcode on the 386 and
; early 486 this project still targets on VLB, RDMSR is one without MSR
; support, and the MTRR registers exist only when the MTRR bit is set. No MSR
; is read unless both MSR and MTRR are present.
;
; Shared with include\velocity9x\mtrr.h, which is the C view of the same
; flags; check-tree.ps1 asserts the two agree.
V9X_MTRR_CPU_CPUID    EQU 0001h
V9X_MTRR_CPU_MSR      EQU 0002h
V9X_MTRR_CPU_MTRR     EQU 0004h
V9X_MTRR_CPU_PGE      EQU 0008h
V9X_MTRR_CPU_OSFXSR   EQU 0010h

; Variable-range pairs read and reported. Eight is what every x86 that
; implements MTRRs exposes; a CPU claiming more is read only this far, and
; because an unread pair can only make the policy decline, that direction is
; safe.
V9X_MTRR_RANGE_MAX    EQU 8

; ---------------------------------------------------------------------------
; Bounds
; ---------------------------------------------------------------------------
;
; Separate limits, so one corrupt BIOS field cannot become an unbounded boot
; delay or an overwrite. Each is checked again by the consumer of any count
; derived from it.
;
; The list and query limits are equal today and still named separately: they
; bound different risks - words read out of a BIOS pointer, versus nested-
; execution BIOS calls that have no timeout - and only one of them is likely
; to ever be lowered.
V9X_VBE_MODE_LIST_MAX     EQU 128
V9X_VBE_MODE_QUERY_MAX    EQU 128

; Records kept for indexed enumeration, and the separate reserved area for
; baseline rescue probes. 64 is well past what any BIOS this project has met
; reports as drivable, and matches V9X_MODE_TABLE_MAX on the display side.
V9X_VBE_CACHE_MAX         EQU 64
V9X_VBE_BASELINE_PROBE_MAX EQU 16

; EDID block 0, and block 1 (the first extension) when block 0's extension
; count (byte V9X_VBE_EDID_EXT_COUNT) is non-zero: the CEA-861 block that names
; HDMI and its audio. Later extensions are not fetched. Each block is
; V9X_VBE_EDID_BYTES; block 1's chunks follow block 0's.
V9X_VBE_EDID_BYTES        EQU 128
V9X_VBE_EDID_CHUNK_BYTES  EQU 16
V9X_VBE_EDID_CHUNKS       EQU 8
V9X_VBE_EDID_EXT_CHUNKS   EQU 8
V9X_VBE_EDID_EXT_COUNT        EQU 126

; ---------------------------------------------------------------------------
; The packed cache record
; ---------------------------------------------------------------------------
;
; Replaces v1's parallel arrays. One record per cached mode, 32 bytes, which is
; the reason for the field order rather than a coincidence: 32 is a power of
; two, so indexing a record is a shift and an add exactly as indexing the
; parallel arrays was. Growing this record past 32 bytes costs that shift, so
; a new field should replace a reserved byte rather than extend the record.
;
; Word fields hold byte-wide VBE fields widened, because every consumer widens
; them anyway and a word keeps the offsets even. The four channel pairs are the
; exception: they are byte pairs, packed two per word, because MODE_MASKS
; returns them packed and nothing needs to address one alone.
;
; storage_depth is BitsPerPixel: the bits one pixel occupies in memory.
; significant_depth is the sum of the three colour channel widths, so XRGB
; 8:8:8:8 is 32 storage and 24 significant. The mini-VDD computes neither; it
; copies BitsPerPixel into storage_depth, leaves significant_depth zero, and
; the host-tested parser fills it in. Ring 0 reports facts.
V9X_VBE_REC_MODE_NUMBER   EQU 0    ; word
V9X_VBE_REC_ATTRIBUTES    EQU 2    ; word
V9X_VBE_REC_BYTES_PER_LINE EQU 4   ; word, legacy BytesPerScanLine
V9X_VBE_REC_LIN_BYTES      EQU 6   ; word, VBE 3 LinBytesPerScanLine, 0 if none
V9X_VBE_REC_WIDTH         EQU 8    ; word
V9X_VBE_REC_HEIGHT        EQU 10   ; word
V9X_VBE_REC_MEMORY_MODEL  EQU 12   ; word, byte field widened
V9X_VBE_REC_STORAGE_DEPTH EQU 14   ; word, byte field widened
V9X_VBE_REC_SIGNIF_DEPTH  EQU 16   ; word, derived by the parser, 0 from ring 0
V9X_VBE_REC_FLAGS         EQU 18   ; word, the V9X_VBE_RF_* bits below
V9X_VBE_REC_PHYS_BASE     EQU 20   ; dword
V9X_VBE_REC_RED           EQU 24   ; byte size, byte position
V9X_VBE_REC_GREEN         EQU 26   ; byte size, byte position
V9X_VBE_REC_BLUE          EQU 28   ; byte size, byte position
V9X_VBE_REC_RSVD          EQU 30   ; byte size, byte position
V9X_VBE_REC_BYTES         EQU 32
V9X_VBE_REC_SHIFT         EQU 5    ; 1 << V9X_VBE_REC_SHIFT = V9X_VBE_REC_BYTES

; Locked-data cost of the caches, stated here so it is reviewable next to the
; bounds that produce it: 64 x 32 = 2048 bytes of list-derived records, 16 x 32
; = 512 bytes of rescue probes, and 256 bytes of EDID (blocks 0 and 1), for
; 2816 bytes. The
; 512-byte V86 scratch the BIOS writes into is allocated separately and is not
; part of this.
V9X_VBE_CACHE_BYTES       EQU V9X_VBE_CACHE_MAX * V9X_VBE_REC_BYTES
V9X_VBE_PROBE_BYTES       EQU V9X_VBE_BASELINE_PROBE_MAX * V9X_VBE_REC_BYTES

; Record flags, in V9X_VBE_REC_FLAGS.
;
; ORIGIN_LIST and ORIGIN_PROBE are what keeps a rescue probe out of indexed
; enumeration: the probes exist so the static LFB path can still find its
; active mode's aperture when the BIOS list was unusable, and admitting them as
; discovered modes would let an invalid list contribute rows after all.
;
; MASKS_LINEAR and MASKS_LEGACY record which colour fields the layout came
; from. A VBE 3 record whose linear colour fields are all zero falls back to
; the legacy ones, and a driver that cannot tell the two cases apart cannot
; explain a transposed channel later.
V9X_VBE_RF_ORIGIN_LIST    EQU 0001h
V9X_VBE_RF_ORIGIN_PROBE   EQU 0002h
V9X_VBE_RF_MASKS_LINEAR   EQU 0004h
V9X_VBE_RF_MASKS_LEGACY   EQU 0008h
V9X_VBE_RF_LIN_STRIDE     EQU 0010h  ; LinBytesPerScanLine was reported non-zero
V9X_VBE_RF_ORIGIN_SWEEP   EQU 0020h  ; described only after being set

; ---------------------------------------------------------------------------
; STATUS
; ---------------------------------------------------------------------------
;
; out: AX=1
;      EBX = V86 scratch segment, or 0 if one was never obtained
;      ECX = listed count | (queried count << 16)
;      EDX = cached count | (rescue-probe count << 16)
;      ESI = the V9X_VBE_ST_* flags below
;
; Counts and flags are reported separately on purpose. "Zero cached records"
; has several causes with different fixes - no VxD, a refused 4F00h, a mode
; list that never terminated, a BIOS that refused every 4F01h - and a single
; validity bit cannot tell a field report which one happened.
V9X_VBE_ST_CTRL_VALID     EQU 0001h  ; 4F00h answered credibly
V9X_VBE_ST_LIST_VALID     EQU 0002h  ; the walk produced a trustworthy list
V9X_VBE_ST_LIST_TERM      EQU 0004h  ; FFFFh seen within the word limit
V9X_VBE_ST_LIST_OVERFLOW  EQU 0008h  ; hit V9X_VBE_MODE_LIST_MAX first
V9X_VBE_ST_LIST_FLAGGED   EQU 0010h  ; a listed value carried set-mode flag bits
V9X_VBE_ST_LIST_UNREACHED EQU 0020h  ; VideoModePtr null or not addressable
V9X_VBE_ST_CACHE_FULL     EQU 0040h  ; more admissible records than cache slots
V9X_VBE_ST_QUERY_FAILED   EQU 0080h  ; a listed 4F01h answered neither 004Fh nor 014Fh
V9X_VBE_ST_EDID_VALID     EQU 0100h  ; a 128-byte block 0 was collected
V9X_VBE_ST_EDID_NO_DDC    EQU 0200h  ; 4F15h reported no DDC support
V9X_VBE_ST_EDID_FAILED    EQU 0400h  ; DDC claimed, read refused
V9X_VBE_ST_COLLECT_OFF    EQU 0800h  ; assembled without collection at all
V9X_VBE_ST_QUERY_LIMIT    EQU 1000h  ; first-drop BIOS-call clamp stopped queries
V9X_VBE_ST_SWEEP_RAN      EQU 2000h  ; the set-and-ask-again pass was assembled in
V9X_VBE_ST_SWEEP_UNRESTORED EQU 4000h ; the sweep could not put the entry mode back
V9X_VBE_ST_QUERY_UNAVAIL  EQU 8000h  ; a listed 4F01h answered 014Fh (mode not available)
