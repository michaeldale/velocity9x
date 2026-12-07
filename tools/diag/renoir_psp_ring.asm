; AMD Renoir/Cezanne PSP probe VxD (RNPS): the PSP's kernel-mode (GPCOM)
; ring, and through it the TMR and SDMA0's microcode.
;
; docs\plans\ati-cezanne-psp-loading.md, Linux v6.12 psp_v12_0.c and
; amdgpu_psp.c. Two modes, both fixed sequences (no caller registers):
;
;   1  Phase 1. psp_v12_0_ring_create without psp_v12_0_reroute_ih
;      (Windows 98 has no IH ring): C2PMSG_69/70 = the ring's GPU address,
;      C2PMSG_71 = its size (1000h), C2PMSG_64 =
;      GFX_CTRL_CMD_ID_INIT_GPCOM_RING (20000h); about 20 ms; poll C2PMSG_64
;      for bit 31 with bits 15:0 (status) zero. Then psp_v12_0_ring_stop:
;      C2PMSG_64 = GFX_CTRL_CMD_ID_DESTROY_RINGS (30000h), wait, poll.
;   2  Phase 2. The same ring create; then two commands through the ring,
;      psp_ring_cmd_submit's way (one 64-byte psp_gfx_rb_frame per command,
;      the write pointer in dwords to C2PMSG_67, completion when the fence
;      value lands in the fence buffer, then the response status at +864
;      of the 1024-byte psp_gfx_cmd_resp):
;        GFX_CMD_ID_SETUP_TMR (5): 4 MiB at carve-out offset 64 MiB, its GPU
;          address, virt_phy_addr = 1 and its system physical address
;          (amdgpu_gmc_vram_pa: MC_VM_FB_OFFSET << 24 plus the offset);
;        GFX_CMD_ID_LOAD_IP_FW (6), GFX_FW_TYPE_SDMA0 (9): the caller's image
;          payload (green_sardine_sdma.bin from ucode_array_offset_bytes,
;          ucode_size_bytes long), copied to carve-out offset 73 MiB;
;      then SDMA0's state is read, and the ring destroyed as in mode 1. The
;      TMR and the loaded microcode stay until the next restart; SDMA0
;      stays halted.
;   3  Mode 2, then, if the load answered status 0, the SDMA0 test below.
;   4  The SDMA0 test alone, for a boot whose image is already loaded.
;   5  The graphics set (the PSP plan's Phase 4, first half): ring create,
;      SETUP_TMR as mode 2, then LOAD_IP_FW once per entry of a table the
;      caller puts at the start of the image area (a count, then up to 12
;      pairs of fw type and payload bytes; the payloads follow, in table
;      order), stopping at the first that does not answer status 0; the
;      ring destroyed. The caller builds Linux's psp_load_non_psp_fw order
;      for GC 9.3: SDMA0, CP_CE, CP_PFP, CP_ME, CP_MEC, CP_MEC_ME1 (the
;      jump table), the RLC restore lists CNTL, GPM, SRM, RLC_G. Nothing
;      is started. Before the ring and after the destroy it reads, and
;      never writes, 29 GC registers (PSGcRegs): GFXHUB's aperture and
;      VM state, GRBM/CP/RLC status and control, SCRATCH_REG0 and two
;      microcode address ports.
;   6  The gfx ring test (Phase 4, second half), for a boot whose set is
;      already loaded by mode 5, which leaves the RLC running: Linux's
;      gfx_v9_0_cp_gfx_resume and gfx_v9_0_ring_test_ring, without the
;      clear-state preamble and without doorbells: CP_RB_WPTR_DELAY 0,
;      CP_RB_VMID 0, CP_RB0_CNTL RB_BUFSZ 10 RB_BLKSZ 8 (an 8 KiB ring),
;      WPTR 0, RPTR_ADDR and WPTR_POLL_ADDR in the carve-out, CNTL again
;      after the settle, RB0_BASE, DOORBELL_EN 0, CP_MAX_CONTEXT 7,
;      CP_DEVICE_ID 1, CP_ME_CNTL's CE/PFP/ME halts cleared; then
;      SCRATCH_REG0 = CAFEDEADh by MMIO and, on the ring, the packets
;      gfx_v9_0_cp_gfx_start sends except the clear-state context
;      registers and CLEAR_STATE (which read the RLC's CSIB, not set up
;      here): PREAMBLE_CNTL begin, CONTEXT_CONTROL 80000000h twice,
;      PREAMBLE_CNTL end, SET_BASE CE_PARTITION_BASE 8000h 8000h,
;      SET_UCONFIG_REG VGT_INDEX_TYPE 0; then SET_UCONFIG_REG SCRATCH_REG0 =
;      DEADBEEFh; padded to 256 dwords with one NOP (gfx9 align_mask
;      FFh), WPTR = 256 dwords; SCRATCH_REG0 polled. (Boot 63's first
;      run, with the scratch write alone, left PFP, CE and RCIU busy and
;      the scratch unwritten.) Then CE, PFP and ME halted again. GC
;      registers read before and after. Needs a CP never started since
;      the restart: its read pointer is not reset here. At the stall or
;      the result, the CP's own stall registers are read (CP_STALLED_STAT1
;      to 3, CP_BUSY_STAT, CP_CPF_STATUS, CP_CPF_BUSY_STAT,
;      CP_CPF_STALLED_STAT1, CP_ROQ_RB_STAT, CP_CE_HEADER_DUMP).
;      Switches, in the mode dword's bits 8 up, each a step of Linux's
;      gfx_v9_0_hw_init before the CP, done in Linux's order before the
;      ring setup: 100h golden_settings_gc_9_1_rn (12 read-modify-writes,
;      soc15_program_register_sequence); 200h constants_init's GRBM_CNTL
;      READ_TIMEOUT FFh and VMID 0's SH_MEM_CONFIG (ALIGNMENT_MODE
;      unaligned) and SH_MEM_BASES 0; 400h rlc_resume's RLC stop
;      (RLC_ENABLE_F32 0, settle), RLC_CGCG_CGLS_CTRL 0, RLC start;
;      800h csb: gfx_v9_0_init_csb (the clear-state stream of
;      renoir_gfx9_clear_state.inc, 904 dwords, in the carve-out, and
;      RLC_CSIB_ADDR_HI/LO/LENGTH at it), done before 400h's RLC start as
;      rlc_resume does, and the ring then carries cp_gfx_start's whole
;      sequence: that stream (ending in CLEAR_STATE), SET_BASE,
;      VGT_INDEX_TYPE, then the scratch write, padded to 1024 dwords;
;      1000h bcast: GRBM_GFX_INDEX = E0000000h (SE, SH and instance
;      broadcast), first. GRBM_GFX_INDEX is read before any step.
;      2000h hub: gfxhub_v1_0_gart_enable for VMID 0, after bcast and
;      before the rest, as gmc_v9_0_hw_init runs before gfx_v9_0_hw_init
;      (PS_Cp_Hub). 4000h mec: CP_MEC_CNTL 0 (MEC unhalted, as
;      kcq_resume leaves it before Linux's ring test) after the gfx
;      unhalt, and the value found written back at the end. GFXHUB's
;      protection-fault status and address and VM_L2_STATUS are read
;      with the stall registers, the fault status also before any step.
;
; The SDMA0 test (Phase 2's second half): sdma_v4_0_start for one gfx ring
; with the microcode already loaded by the PSP: SEM_WAIT_FAIL_TIMER_CNTL 0;
; GFX_RB_CNTL RB_SIZE 10 (1024 dwords), RPTR_WRITEBACK_ENABLE; RPTR,
; WPTR 0 (MINOR_PTR_UPDATE around it); RPTR_ADDR the writeback slot;
; RB_BASE the ring; no doorbell, no write-pointer polling; RB_ENABLE;
; IB_ENABLE; SDMA0_CNTL UTC_L1_ENABLE; F32_CNTL HALT 0. The ring then
; holds a fixed program, padded with NOPs to eight dwords as amdgpu
; pads: SDMA_OP_WRITE of DEADBEEFh (sdma_v4_0_ring_test_ring), a 4 KiB
; SDMA_OP_CONST_FILL of 5A5A5A5Ah (byte-identical, so the fill size field
; cannot matter), a 4 KiB SDMA_OP_COPY linear of a CPU-written pattern
; (sdma_v4_0_emit_fill_buffer / _copy_buffer: counts are bytes - 1), and
; SDMA_OP_FENCE of 600DF00Dh. The write pointer goes in in bytes
; (sdma_v4_0_ring_set_wptr: wptr << 2). After the fence lands, or the
; wait gives up, the results are compared through BAR0, and the ring is
; disabled and SDMA0 halted again, as the probe found it.
;
; Written, and nothing else: MP0 C2PMSG_64, 67, 69, 70, 71 (BAR5
; 58200h-5821Ch; mp_12_0_0_offset.h indices in MP0_BASE segment 16000h,
; times four); NBIO HDP_MEM_COHERENCY_FLUSH_CNTL (BAR5 385Ch, nbio_7_0
; index F7h in segment D20h: the HDP write flush hdp_v4_0_flush_hdp does
; through its remap page, which Linux sets up and this does not) and HDP
; HDP_READ_CACHE_INVALIDATE (BAR5 3FC4h, hdp_4_0 index D1h in segment
; F20h); the carve-out through BAR0 at 72 MiB (ring, command and fence
; buffers, 12 KiB, zeroed first) and, in mode 2, at 73 MiB (the image,
; at most 32 KiB); in modes 3 and 4, SDMA0's gfx ring, IB, CNTL, F32,
; doorbell and semaphore registers above (BAR5 4A04h-4C54h), and the
; carve-out at 74 MiB (SDMA ring, read-pointer writeback, write and fence
; slots) and 75 MiB (fill, source and destination). Read beside them: C2PMSG_81, MMHUB's
; MC_VM_FB_LOCATION_BASE and MC_VM_FB_OFFSET (BAR5 6A0B0h, 6A05Ch), and
; SDMA0's UCODE_ADDR, STATUS_REG, F32_CNTL and VERSION (BAR5 4980h-4A54h).
; Refused before any write: a device other than 1002:1638, a BAR0 that is
; not a 64-bit memory BAR below 4 GiB, a BAR5 that is not 32-bit, an FB
; base or offset of 0 or all ones, C2PMSG_64 without its ready flag, or in
; mode 2 an image of 0 or more than 32 KiB, or not a whole number of
; dwords.
;
; Interrupts stay enabled; every wait is a bounded register-read loop.

.386p

.xlist
include VMM.INC
include VWIN32.INC
.list

Declare_Virtual_Device RNPS, 1, 0, PS_Control, \
                       Undefined_Device_ID, Undefined_Init_Order, , ,

PS_MAGIC                equ 53504e52h ; "RNPS"
PS_DIOC_RUN             equ 1
PS_VENDOR_ATI           equ 1002h
PS_DEVICE_CEZANNE       equ 1638h
PS_CFG_BAR0             equ 10h
PS_CFG_BAR0_HIGH        equ 14h
PS_CFG_BAR5             equ 24h
PS_BAR_IO               equ 00000001h
PS_BAR_TYPE_MASK        equ 00000006h
PS_BAR_TYPE_64          equ 00000004h

; BAR5 pages, and offsets within them.
PS_PAGE_BYTES           equ 1000h
PS_HDP_PAGE             equ 00003000h
PS_HDP_FLUSH            equ 085ch       ; 385Ch
PS_HDP_INVALIDATE       equ 0fc4h       ; 3FC4h
PS_SDMA_PAGE            equ 00004000h
PS_SDMA0_UCODE_ADDR     equ 0980h
PS_SDMA0_STATUS_REG     equ 0a14h
PS_SDMA0_F32_CNTL       equ 0a28h
PS_SDMA0_VERSION        equ 0a54h
; sdma0_4_0_offset.h indices in SDMA0_BASE segment 1260h, times four,
; minus the page (4000h).
PS_SDMA0_CNTL           equ 09f0h
PS_SDMA0_SEM_WAIT_FAIL  equ 0a04h
PS_SDMA0_GFX_RB_CNTL    equ 0b80h
PS_SDMA0_GFX_RB_BASE    equ 0b84h
PS_SDMA0_GFX_RB_BASE_HI equ 0b88h
PS_SDMA0_GFX_RB_RPTR    equ 0b8ch
PS_SDMA0_GFX_RB_RPTR_HI equ 0b90h
PS_SDMA0_GFX_RB_WPTR    equ 0b94h
PS_SDMA0_GFX_RB_WPTR_HI equ 0b98h
PS_SDMA0_GFX_WPTR_POLL  equ 0b9ch
PS_SDMA0_GFX_RPTR_ADDR_HI equ 0ba0h
PS_SDMA0_GFX_RPTR_ADDR_LO equ 0ba4h
PS_SDMA0_GFX_IB_CNTL    equ 0ba8h
PS_SDMA0_GFX_CTX_STATUS equ 0bc4h
PS_SDMA0_GFX_DOORBELL   equ 0bc8h
PS_SDMA0_GFX_MINOR_PTR  equ 0c54h
; Fields (sdma0_4_0_sh_mask.h).
PS_RB_ENABLE            equ 00000001h
PS_RB_SIZE_1024         equ (10 SHL 1)
PS_RB_SIZE_MASK         equ 0000003eh
PS_RPTR_WRITEBACK       equ 00001000h
PS_IB_ENABLE            equ 00000001h
PS_UTC_L1_ENABLE        equ 00000002h
PS_F32_HALT             equ 00000001h
PS_DOORBELL_ENABLE      equ 10000000h
PS_POLL_ENABLE          equ 00000001h

; The SDMA0 test's carve-out: ring and slots at 74 MiB, data at 75 MiB.
PS_SD_OFFSET            equ 04a00000h
PS_SD_BYTES             equ 4000h
PS_SD_RPTR_AT           equ 1000h
PS_SD_WRITE_AT          equ 2000h
PS_SD_FENCE_AT          equ 3000h
PS_DATA_OFFSET          equ 04b00000h
PS_DATA_BYTES           equ 21000h
PS_FILL_AT              equ 0
PS_SRC_AT               equ 10000h
PS_DST_AT               equ 20000h
PS_BLOCK_BYTES          equ 1000h
PS_WRITE_VALUE          equ 0deadbeefh
PS_FILL_VALUE           equ 5a5a5a5ah
PS_FENCE_VALUE          equ 600df00dh
PS_PATTERN_STEP         equ 01010101h
; Packet headers (sdma_v4_0 vega10_sdma_pkt_open.h): op 7:0, sub-op 15:8.
PS_OP_NOP               equ 0
PS_OP_COPY_LINEAR       equ 1
PS_OP_WRITE             equ 2
PS_OP_FENCE             equ 5
PS_OP_CONST_FILL        equ 0bh
PS_PROGRAM_DWORDS       equ 24          ; 21, padded to a multiple of 8
PS_SDMA_BYTES           equ 2000h       ; SDMA0's registers, two pages
PS_GOLDEN_COUNT         equ 10
PS_MP0_PAGE             equ 00058000h
PS_MP0_C2PMSG_64        equ 0200h
PS_MP0_C2PMSG_67        equ 020ch
PS_MP0_C2PMSG_69        equ 0214h
PS_MP0_C2PMSG_70        equ 0218h
PS_MP0_C2PMSG_71        equ 021ch
PS_MP0_C2PMSG_81        equ 0244h
PS_MM_PAGE              equ 0006a000h
PS_MM_FB_OFFSET         equ 005ch
PS_MM_FB_LOCATION_BASE  equ 00b0h

; The carve-out: buffers at 72 MiB (ring, command, fence), the image at
; 73 MiB, the TMR at 64 MiB.
PS_BUF_OFFSET           equ 04800000h
PS_BUF_BYTES            equ 3000h
PS_RING_BYTES           equ 1000h
PS_CMD_AT               equ 1000h
PS_FENCE_AT             equ 2000h
PS_FW_OFFSET            equ 04900000h
PS_FW_MAX               equ 80000h      ; mode 5's whole set; below 74 MiB
; Mode 5's table at the start of the image area: count, then pairs.
PS_GFX_MAX_ENTRIES      equ 12
PS_GFX_TABLE_BYTES      equ 4 + PS_GFX_MAX_ENTRIES * 8
; All of BAR5, for mode 5's GC reads (gc_9_0_offset.h indices, GC_BASE
; segments 2000h and A000h, times four).
PS_MMIO_BYTES           equ 80000h
PS_GC_REG_COUNT         equ 29

; Mode 6: the CP's ring at carve-out 76 MiB, the read-pointer writeback
; and write-pointer poll slots after it. GC registers (gc_9_0_offset.h,
; BAR5 offsets) and fields (gc_9_0_sh_mask.h).
PS_CP_OFFSET            equ 04c00000h
PS_CP_BYTES             equ 5000h
PS_CP_ZERO_AT           equ 4000h       ; hub's zeroed page, 4 KiB aligned
PS_CP_RPTR_AT           equ 2000h       ; after the 8 KiB ring
PS_CP_WPTR_AT           equ 2008h
PS_CP_CSB_AT            equ 3000h       ; the clear-state buffer (csb)
PS_CP_RING_SHORT        equ 256         ; dwords written without csb
PS_CP_RING_LONG         equ 1024        ; with csb, of the ring's 2048
PS_GC_CP_RB_WPTR_DELAY  equ 08704h
PS_GC_CP_RB0_RPTR       equ 08700h
PS_GC_CP_ME_CNTL        equ 086d8h
PS_GC_GRBM_STATUS       equ 08010h
PS_GC_CP_STAT           equ 08680h
PS_GC_CP_RB0_BASE       equ 0c100h
PS_GC_CP_RB0_CNTL       equ 0c104h
PS_GC_CP_RB0_RPTR_ADDR  equ 0c10ch
PS_GC_CP_RB0_RPTR_ADDR_HI equ 0c110h
PS_GC_CP_RB_WPTR_POLL_LO equ 0c118h
PS_GC_CP_RB_WPTR_POLL_HI equ 0c11ch
PS_GC_CP_DEVICE_ID      equ 0c12ch
PS_GC_CP_RB_VMID        equ 0c144h
PS_GC_CP_RB0_WPTR       equ 0c150h
PS_GC_CP_RB0_WPTR_HI    equ 0c154h
PS_GC_CP_RB_DOORBELL    equ 0c164h
PS_GC_CP_MAX_CONTEXT    equ 0c2b8h
PS_GC_CP_RB0_BASE_HI    equ 0c2c4h
PS_GC_RLC_CNTL          equ 3b000h
PS_GC_RLC_STAT          equ 3b010h
PS_GC_SCRATCH_REG0      equ 30100h
PS_CP_RB0_CNTL_VALUE    equ 080ah       ; RB_BUFSZ 10, RB_BLKSZ 8: 8 KiB
PS_CP_HALTS             equ 15000000h   ; CE_HALT, PFP_HALT, ME_HALT
PS_CP_DOORBELL_EN       equ 40000000h
PS_CP_MAX_CONTEXT_VALUE equ 7           ; max_hw_contexts 8, minus 1
PS_RPTR_ADDR_HI_MASK    equ 0000ffffh
; soc15d.h: PACKET3(op, n) = 3 << 30 | n << 16 | op << 8.
PS_PKT3_SET_UCONFIG_1   equ 0c0017900h  ; SET_UCONFIG_REG (79h), one value
PS_SCRATCH_UCONFIG      equ 40h         ; C040h - SET_UCONFIG_REG_START C000h
PS_PKT3_NOP             equ 0c0001000h  ; NOP (10h); count n in 29:16
PS_CP_HEAD_DWORDS       equ 7           ; PSCpHead
PS_CP_TAIL_DWORDS       equ 10          ; PSCpTail
PS_SCRATCH_BEFORE       equ 0cafedeadh
PS_SCRATCH_VALUE        equ 0deadbeefh
PS_CP_POLL_MAX          equ 2000000
PS_R_CP                 equ 148 * 4     ; mode 6's own dwords, 148-159
PS_R_CP_STALL           equ 160 * 4     ; 160-168, PSCpStallRegs
PS_R_CP_FLAGS           equ 169 * 4
PS_R_CP_STEPS           equ 170 * 4     ; 170-174, see PS_Cp_Steps
PS_CP_STALL_COUNT       equ 9
PS_CP_GOLDEN_COUNT      equ 12
; Mode 6 switches (PSCpFlags, the mode dword >> 8).
PS_CPF_GOLDEN           equ 1
PS_CPF_CONSTANTS        equ 2
PS_CPF_RLC_RESTART      equ 4
PS_CPF_CSB              equ 8
PS_CPF_BROADCAST        equ 10h
PS_GC_GRBM_GFX_INDEX    equ 30800h
PS_GRBM_BROADCAST       equ 0e0000000h  ; SE, INSTANCE, SH broadcast writes
PS_GC_RLC_CSIB_ADDR_LO  equ 3b288h
PS_GC_RLC_CSIB_ADDR_HI  equ 3b28ch
PS_GC_RLC_CSIB_LENGTH   equ 3b290h
PS_R_CP_GFX_INDEX       equ 175 * 4
PS_R_CP_FAULT           equ 176 * 4     ; 176-179 at the stall, see PS_Cp_Test
PS_R_CP_FAULT_BEFORE    equ 180 * 4
PS_R_CP_HUB_POLLS       equ 181 * 4
PS_R_CP_HUB_ACK         equ 182 * 4
PS_R_CP_MEC_BEFORE      equ 183 * 4
PS_R_CP_MEC_RUNNING     equ 184 * 4
PS_R_CP_HUB_PT_BASE     equ 185 * 4
PS_CPF_HUB              equ 20h
PS_CPF_MEC              equ 40h
PS_GC_CP_MEC_CNTL       equ 08234h
; GFXHUB (gc_9_0_offset.h indices in GC segment 2000h, times four) and
; the fields gfxhub_v1_0_gart_enable sets (gc_9_0_sh_mask.h).
PS_GC_VM_L2_CNTL        equ 0a100h
PS_GC_VM_L2_CNTL2       equ 0a104h
PS_GC_VM_L2_CNTL3       equ 0a108h
PS_GC_VM_L2_STATUS      equ 0a10ch
PS_GC_VM_L2_FAULT_CNTL2 equ 0a120h
PS_GC_VM_L2_FAULT_STATUS equ 0a12ch
PS_GC_VM_L2_FAULT_ADDR_LO equ 0a130h
PS_GC_VM_L2_FAULT_ADDR_HI equ 0a134h
PS_GC_VM_L2_FAULT_DEF_LO equ 0a138h
PS_GC_VM_L2_FAULT_DEF_HI equ 0a13ch
PS_GC_VM_L2_ID_LOW_LO   equ 0a144h      ; CONTEXT1_IDENTITY_APERTURE_LOW_ADDR_LO32
PS_GC_VM_L2_ID_LOW_HI   equ 0a148h
PS_GC_VM_L2_ID_HIGH_LO  equ 0a14ch
PS_GC_VM_L2_ID_HIGH_HI  equ 0a150h
PS_GC_VM_L2_ID_PHYS_LO  equ 0a154h      ; CONTEXT_IDENTITY_PHYSICAL_OFFSET_LO32
PS_GC_VM_L2_ID_PHYS_HI  equ 0a158h
PS_GC_VM_L2_CNTL4       equ 0a15ch
PS_GC_VM_CTX0_CNTL      equ 0a200h
PS_GC_VM_INV_ENG17_REQ  equ 0a2d0h
PS_GC_VM_INV_ENG17_ACK  equ 0a318h
PS_GC_VM_INV_ENG0_RANGE_LO equ 0a31ch   ; engine n at + n * 8
PS_GC_VM_INV_ENG0_RANGE_HI equ 0a320h
PS_GC_VM_CTX0_PT_BASE_LO equ 0a3ach
PS_GC_VM_CTX0_PT_BASE_HI equ 0a3b0h
PS_GC_VM_CTX0_PT_START_LO equ 0a42ch
PS_GC_VM_CTX0_PT_START_HI equ 0a430h
PS_GC_VM_CTX0_PT_END_LO equ 0a4ach
PS_GC_VM_CTX0_PT_END_HI equ 0a4b0h
PS_GC_MC_VM_DEFAULT_LSB equ 0a5b0h      ; SYSTEM_APERTURE_DEFAULT_ADDR_LSB
PS_GC_MC_VM_DEFAULT_MSB equ 0a5b4h
PS_GC_MC_VM_MX_L1_TLB   equ 0a61ch
PS_INV_ENGINES          equ 18
PS_INV_RANGE_LO         equ 0ffffffffh
PS_INV_RANGE_HI         equ 1fh
; gmc_v9_0_get_invalidate_req(0, 0): PER_VMID_INVALIDATE_REQ bit 0,
; INVALIDATE_L2_PTES/PDE0/PDE1/PDE2 and INVALIDATE_L1_PTES (bits 18-22).
PS_INV_REQ_VMID0        equ 007c0001h
PS_INV_ACK_VMID0        equ 1
PS_PTE_VALID            equ 1           ; AMDGPU_PTE_VALID, in amdgpu_gmc_pd_addr
PS_GART_LAST_PAGE       equ 1ffh        ; 2 MiB at GPU 0, in 4 KiB pages
PS_TLB_ENABLE_L1        equ 00000001h
PS_TLB_ACCESS_MODE_MASK equ 00000018h   ; SYSTEM_ACCESS_MODE, 3
PS_TLB_UNMAPPED_ACCESS  equ 00000020h   ; SYSTEM_APERTURE_UNMAPPED_ACCESS, 0
PS_TLB_ADVANCED_MODEL   equ 00000040h
PS_TLB_MTYPE_MASK       equ 00001800h   ; MTYPE, MTYPE_UC (3)
PS_TLB_ATC_EN           equ 00002000h
PS_L2_ENABLE_CACHE      equ 00000001h
PS_L2_FRAGMENT          equ 00000002h
PS_L2_PDE0_TAG_MODE     equ 00000100h   ; L2_PDE0_CACHE_TAG_GENERATION_MODE, 0
PS_L2_PDE_FAULT_CLASS   equ 00040000h   ; PDE_FAULT_CLASSIFICATION, 0
PS_L2_ID_ACCESS_MASK    equ 00180000h   ; CONTEXT1_IDENTITY_ACCESS_MODE, 1
PS_L2_ID_ACCESS_1       equ 00080000h
PS_L2_ID_FRAGMENT_MASK  equ 03e00000h   ; IDENTITY_MODE_FRAGMENT_SIZE, 0
PS_L2_INVALIDATE_ALL    equ 00000003h   ; CNTL2 INVALIDATE_ALL_L1_TLBS, _L2_CACHE
; VM_L2_CNTL3: mmVM_L2_CNTL3_DEFAULT 80100007h with translate_further's
; BANK_SELECT 12 and L2_CACHE_BIGK_FRAGMENT_SIZE 9 (Renoir sets
; translate_further: gmc_v9_0_sw_init, three-level page tables).
PS_L2_CNTL3_VALUE       equ 8014800ch
; VM_L2_CNTL4: mmVM_L2_CNTL4_DEFAULT C1h with VMC_TAP_PDE/PTE_REQUEST_PHYSICAL 0.
PS_L2_CNTL4_VALUE       equ 00000001h
PS_FAULT_PTE_READ_RETRY equ 00040000h   ; FAULT_CNTL2 ACTIVE_PAGE_MIGRATION_PTE_READ_RETRY
PS_CTX_ENABLE           equ 00000001h
PS_CTX_DEPTH_MASK       equ 00000006h   ; PAGE_TABLE_DEPTH, vmid0's 0
PS_CTX_BLOCK_MASK       equ 00000078h   ; PAGE_TABLE_BLOCK_SIZE, vmid0's 0
PS_CTX_RETRY            equ 00000080h   ; RETRY_PERMISSION_OR_INVALID_PAGE_FAULT, 0
PS_GC_GRBM_CNTL         equ 08000h
PS_GRBM_READ_TIMEOUT    equ 000000ffh
PS_GC_SH_MEM_CONFIG     equ 08c34h
PS_GC_SH_MEM_BASES      equ 08c28h
PS_SH_MEM_UNALIGNED     equ 3 SHL 3     ; ALIGNMENT_MODE, SH_MEM_ALIGNMENT_MODE_UNALIGNED
PS_GC_RLC_CGCG_CGLS     equ 3b124h
PS_GC_GB_ADDR_CONFIG    equ 098f8h
PS_RLC_ENABLE_F32       equ 00000001h
PS_TMR_OFFSET           equ 04000000h
PS_TMR_BYTES            equ 00400000h

; psp_gfx_if.h / amdgpu_psp.h.
PS_CMD_INIT_GPCOM_RING  equ 00020000h  ; PSP_RING_TYPE__KM (2) << 16
PS_CMD_DESTROY_RINGS    equ 00030000h
PS_RESPONSE_FLAG        equ 80000000h
PS_RESPONSE_MASK        equ 8000ffffh
PS_GFX_SETUP_TMR        equ 5
PS_GFX_LOAD_IP_FW       equ 6
PS_FW_TYPE_SDMA0        equ 9
PS_TMR_VIRT_PHY_ADDR    equ 2           ; tmr_flags bit 1
PS_CMD_ID_AT            equ 8           ; psp_gfx_cmd_resp.cmd_id
PS_CMD_FIELDS_AT        equ 28          ; .cmd
PS_RESP_STATUS_AT       equ 864         ; .resp.status
PS_RESP_FW_LO_AT        equ 872         ; .resp.fw_addr_lo
PS_RESP_FW_HI_AT        equ 876
PS_FRAME_DWORDS         equ 16          ; psp_gfx_rb_frame, 64 bytes
PS_RING_DWORDS          equ 400h

; Linux's mdelay(20), as register reads of C2PMSG_81 (about 1 us each over
; PCIe), and its waits, generously bounded.
PS_SETTLE_READS         equ 20000
PS_POLL_MAX             equ 4000000
PS_FENCE_POLL_MAX       equ 2000000

; Status bits.
PS_ST_ATI               equ 00000001h
PS_ST_NOT_CEZANNE       equ 00000002h
PS_ST_BASE_INVALID      equ 00000004h
PS_ST_MAPPED            equ 00000008h
PS_ST_FB_INVALID        equ 00000010h
PS_ST_NOT_READY         equ 00000020h
PS_ST_CREATE_TIMEOUT    equ 00000040h
PS_ST_CREATE_ERROR      equ 00000080h
PS_ST_CREATED           equ 00000100h
PS_ST_DESTROY_TIMEOUT   equ 00000200h
PS_ST_DESTROYED         equ 00000400h
PS_ST_ADDRESS_INVALID   equ 00000800h
PS_ST_IMAGE_INVALID     equ 00001000h
PS_ST_TMR_TIMEOUT       equ 00002000h
PS_ST_TMR_OK            equ 00004000h
PS_ST_LOAD_TIMEOUT      equ 00008000h
PS_ST_LOAD_OK           equ 00010000h
PS_ST_MODE_INVALID      equ 00020000h
PS_ST_SDMA_RAN          equ 00040000h
PS_ST_SDMA_TIMEOUT      equ 00080000h
PS_ST_SDMA_EXACT        equ 00100000h
PS_ST_GFX_LOADED        equ 00200000h   ; every mode-5 entry status 0
PS_ST_TABLE_INVALID     equ 00400000h
PS_ST_CP_TIMEOUT        equ 00800000h
PS_ST_CP_RAN            equ 01000000h   ; SCRATCH_REG0 became DEADBEEFh

; Input: configuration address, mode, image bytes, image.
PS_IN_CONFIG            equ 0
PS_IN_MODE              equ 4
PS_IN_FW_BYTES          equ 8
PS_IN_FW                equ 12
PS_IN_MIN_BYTES         equ 12

; Output, in dwords. Must match renoir_psp_ring_win32.c's key table.
; Dwords 64 on are mode 5's: entries loaded with status 0, then each
; entry's response status, each entry's fence polls, then the GC reads
; before and after.
PS_RESULT_DWORDS        equ 186
PS_R_GFX_LOADED         equ 64 * 4
PS_R_GFX_STATUS         equ 65 * 4
PS_R_GFX_POLLS          equ 77 * 4
PS_R_GC_BEFORE          equ 90 * 4
PS_R_GC_AFTER           equ 119 * 4

VxD_LOCKED_DATA_SEG
PSResult label dword
    dd PS_MAGIC                 ; 00 magic
    dd 0                        ; 01 status
    dd 0                        ; 02 id dword at configuration 00h
    dd 0                        ; 03 BAR0 low
    dd 0                        ; 04 BAR0 high
    dd 0                        ; 05 BAR5
    dd 0                        ; 06 0CF8h found and restored
    dd 0                        ; 07 MM_MC_VM_FB_LOCATION_BASE
    dd 0                        ; 08 ring GPU address low
    dd 0                        ; 09 ring GPU address high
    dd 0                        ; 10 C2PMSG_64 before
    dd 0                        ; 11 C2PMSG_67 before
    dd 0                        ; 12 C2PMSG_69 before
    dd 0                        ; 13 C2PMSG_70 before
    dd 0                        ; 14 C2PMSG_71 before
    dd 0                        ; 15 C2PMSG_81 before
    dd 0                        ; 16 C2PMSG_64 after create
    dd 0                        ; 17 polls for create
    dd 0                        ; 18 C2PMSG_67 after create
    dd 0                        ; 19 C2PMSG_69 after create
    dd 0                        ; 20 C2PMSG_70 after create
    dd 0                        ; 21 C2PMSG_71 after create
    dd 0                        ; 22 C2PMSG_64 after destroy
    dd 0                        ; 23 polls for destroy
    dd 0                        ; 24 C2PMSG_67 after destroy
    dd 0                        ; 25 C2PMSG_81 after
    dd 0                        ; 26 first ring dword after
    dd 0                        ; 27 fence dword after
    dd 0                        ; 28 mode
    dd 0                        ; 29 MM_MC_VM_FB_OFFSET
    dd 0                        ; 30 TMR GPU address low
    dd 0                        ; 31 TMR GPU address high
    dd 0                        ; 32 TMR system address low
    dd 0                        ; 33 TMR system address high
    dd 0                        ; 34 SETUP_TMR fence polls
    dd 0                        ; 35 SETUP_TMR response status
    dd 0                        ; 36 C2PMSG_67 after SETUP_TMR
    dd 0                        ; 37 image bytes copied
    dd 0                        ; 38 LOAD_IP_FW fence polls
    dd 0                        ; 39 LOAD_IP_FW response status
    dd 0                        ; 40 LOAD_IP_FW response fw_addr low
    dd 0                        ; 41 LOAD_IP_FW response fw_addr high
    dd 0                        ; 42 SDMA0_UCODE_ADDR before
    dd 0                        ; 43 SDMA0_F32_CNTL before
    dd 0                        ; 44 SDMA0_UCODE_ADDR after
    dd 0                        ; 45 SDMA0_STATUS_REG after
    dd 0                        ; 46 SDMA0_F32_CNTL after
    dd 0                        ; 47 SDMA0_VERSION after
    dd 0                        ; 48 SDMA0_STATUS_REG before the start
    dd 0                        ; 49 GFX_RB_CNTL as enabled
    dd 0                        ; 50 fence polls
    dd 0                        ; 51 write slot after
    dd 0                        ; 52 fence slot after
    dd 0                        ; 53 fill dwords wrong
    dd 0                        ; 54 first wrong fill dword
    dd 0                        ; 55 copy dwords wrong
    dd 0                        ; 56 first wrong copy dword
    dd 0                        ; 57 GFX_RB_RPTR after
    dd 0                        ; 58 GFX_RB_WPTR after
    dd 0                        ; 59 SDMA0_STATUS_REG after
    dd 0                        ; 60 SDMA0_F32_CNTL while running
    dd 0                        ; 61 read-pointer writeback slot
    dd 0                        ; 62 GFX_CONTEXT_STATUS after
    dd 0                        ; 63 SDMA0_F32_CNTL after the re-halt
    dd (PS_RESULT_DWORDS - 64) dup (0) ; 64-185 modes 5 and 6
PSConfig     dd 0
PSCpFlags    dd 0
PSCpRingDwords dd 0
PSMode       dd 0
PSFwBytes    dd 0
PSFwSource   dd 0
PSMp0        dd 0
PSMm         dd 0
PSHdp        dd 0
PSSdma       dd 0
PSBuf        dd 0
PSFw         dd 0
PSFence      dd 0
PSSd         dd 0
PSData       dd 0
PSSdGpuLo    dd 0
PSSdGpuHi    dd 0
PSMmio       dd 0
PSCp         dd 0
PSGfxSource  dd 0
PSGfxIndex   dd 0
; Mode 5's GC reads, BAR5 offsets, in PSResult order (win32 key table).
PSGcRegs label dword
    dd 0a600h   ; GFXHUB MC_VM_FB_LOCATION_BASE
    dd 0a604h   ; MC_VM_FB_LOCATION_TOP
    dd 0a5ach   ; MC_VM_FB_OFFSET
    dd 0a614h   ; MC_VM_SYSTEM_APERTURE_LOW_ADDR
    dd 0a618h   ; MC_VM_SYSTEM_APERTURE_HIGH_ADDR
    dd 0a61ch   ; MC_VM_MX_L1_TLB_CNTL
    dd 0a200h   ; VM_CONTEXT0_CNTL
    dd 0a100h   ; VM_L2_CNTL
    dd 0a610h   ; MC_VM_AGP_BASE
    dd 0a60ch   ; MC_VM_AGP_BOT
    dd 0a608h   ; MC_VM_AGP_TOP
    dd 08010h   ; GRBM_STATUS
    dd 08008h   ; GRBM_STATUS2
    dd 08680h   ; CP_STAT
    dd 086d8h   ; CP_ME_CNTL
    dd 08234h   ; CP_MEC_CNTL
    dd 08210h   ; CP_CPC_STATUS
    dd 0c104h   ; CP_RB0_CNTL
    dd 08684h   ; CP_ME_HEADER_DUMP
    dd 08688h   ; CP_PFP_HEADER_DUMP
    dd 3b000h   ; RLC_CNTL
    dd 3b010h   ; RLC_STAT
    dd 3b100h   ; RLC_GPM_STAT
    dd 3b1a4h   ; RLC_GPM_GENERAL_6
    dd 3b124h   ; RLC_CGCG_CGLS_CTRL
    dd 3b200h   ; RLC_SRM_CNTL
    dd 30100h   ; SCRATCH_REG0
    dd 3e050h   ; CP_PFP_UCODE_ADDR
    dd 3e0f0h   ; RLC_GPM_UCODE_ADDR
; Mode 6's stall reads, BAR5 offsets, in PSResult order from 160.
PSCpStallRegs label dword
    dd 08674h   ; CP_STALLED_STAT1
    dd 08678h   ; CP_STALLED_STAT2
    dd 08670h   ; CP_STALLED_STAT3
    dd 0867ch   ; CP_BUSY_STAT
    dd 0821ch   ; CP_CPF_STATUS
    dd 08220h   ; CP_CPF_BUSY_STAT
    dd 08224h   ; CP_CPF_STALLED_STAT1
    dd 08780h   ; CP_ROQ_RB_STAT
    dd 08690h   ; CP_CE_HEADER_DUMP
; golden_settings_gc_9_1_rn: BAR5 offset, and-mask, or-mask.
PSCpGolden label dword
    dd 09a00h, 0fffdf3cfh, 00014104h    ; CB_HW_CONTROL
    dd 09a08h, 0ff7fffffh, 0a000000h    ; CB_HW_CONTROL_2
    dd 09834h, 0f00fffffh, 00000400h    ; DB_DEBUG2
    dd 098f8h, 0f3e777ffh, 24000042h    ; GB_ADDR_CONFIG
    dd 09908h, 0f3e777ffh, 24000042h    ; GB_ADDR_CONFIG_READ
    dd 08bf0h, 3fffffffh, 00000001h     ; PA_SC_ENHANCE
    dd 08bf4h, 0ffffffffh, 04040000h    ; PA_SC_ENHANCE_1
    dd 30a04h, 0000ff0fh, 00000000h     ; PA_SC_LINE_STIPPLE_STATE
    dd 09508h, 0fffffeefh, 010b0000h    ; TA_CNTL_AUX
    dd 0ac10h, 0ffffffffh, 00000000h    ; TCP_CHAN_STEER_HI
    dd 0ac0ch, 0ffffffffh, 00003120h    ; TCP_CHAN_STEER_LO
    dd 09c30h, 0ffffffffh, 0000cccch    ; GCEA_PROBE_MAP
; Mode 6's ring program (soc15d.h opcodes; header comment): without
; csb, PSCpHead then PSCpTail; with csb, PSCsb (the clear-state stream
; with CLEAR_STATE, as gfx_v9_0_cp_gfx_start sends it) then PSCpTail.
PSCpHead label dword
    dd 0c0004a00h, 20000000h            ; PREAMBLE_CNTL, BEGIN_CLEAR_STATE
    dd 0c0012800h, 80000000h, 80000000h ; CONTEXT_CONTROL
    dd 0c0004a00h, 30000000h            ; PREAMBLE_CNTL, END_CLEAR_STATE
PSCpTail label dword
    dd 0c0021100h, 3, 8000h, 8000h      ; SET_BASE CE_PARTITION_BASE
    dd 0c0017900h, 20000243h, 0         ; SET_UCONFIG_REG (INDEX_TYPE) VGT_INDEX_TYPE
    dd PS_PKT3_SET_UCONFIG_1, PS_SCRATCH_UCONFIG, PS_SCRATCH_VALUE
include renoir_gfx9_clear_state.inc
; sdma_v4_0.c golden_settings_sdma_4_3, which Linux applies to SDMA IP
; 4.1.2 (Renoir) before the start: page offset, and-mask, or-mask.
PSGolden label dword
    dd 09f4h, 0fe931f07h, 02831f07h     ; SDMA0_CHICKEN_BITS
    dd 09ech, 0ffffffffh, 3f000100h     ; SDMA0_CLK_CTRL
    dd 09f8h, 0018773fh, 00000002h      ; SDMA0_GB_ADDR_CONFIG
    dd 09fch, 0018773fh, 00000002h      ; SDMA0_GB_ADDR_CONFIG_READ
    dd 0b9ch, 0fffffff7h, 00403000h     ; SDMA0_GFX_RB_WPTR_POLL_CNTL
    dd 09e8h, 003fff07h, 40000051h      ; SDMA0_POWER_CNTL
    dd 0e9ch, 0fffffff7h, 00403000h     ; SDMA0_RLC0_RB_WPTR_POLL_CNTL
    dd 101ch, 0fffffff7h, 00403000h     ; SDMA0_RLC1_RB_WPTR_POLL_CNTL
    dd 0aa0h, 000003ffh, 000003e0h      ; SDMA0_UTCL1_PAGE
    dd 0a74h, 0fc000000h, 03fbe1feh     ; SDMA0_UTCL1_WATERMK
VxD_LOCKED_DATA_ENDS

VxD_LOCKED_CODE_SEG

; EAX = PCI configuration address. Returns EAX = configuration dword.
; 0CF8h saved and restored with interrupts off.
BeginProc PS_Pci_Read
    push    ebx
    push    edx
    pushfd
    cli
    mov     ebx, eax
    mov     dx, 0cf8h
    in      eax, dx
    mov     PSResult[24], eax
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
EndProc PS_Pci_Read

; EAX = physical address, ECX = bytes. Returns EAX = linear, CF set on
; failure.
BeginProc PS_Map
    push    ecx
    push    edx
    VMMcall _MapPhysToLinear,<eax,ecx,0>
    pop     edx
    pop     ecx
    cmp     eax, 0ffffffffh
    je      short PS_Map_Failed
    clc
    ret
PS_Map_Failed:
    stc
    ret
EndProc PS_Map

; ESI = MP0 page. Reads C2PMSG_81 PS_SETTLE_READS times (Linux's 20 ms).
BeginProc PS_Settle
    push    eax
    push    ecx
    mov     ecx, PS_SETTLE_READS
PS_Settle_Next:
    mov     eax, [esi+PS_MP0_C2PMSG_81]
    dec     ecx
    jnz     short PS_Settle_Next
    pop     ecx
    pop     eax
    ret
EndProc PS_Settle

; ESI = MP0 page. Polls C2PMSG_64 until its response flag is set. Returns
; EAX = the last value, ECX = reads taken, CF set on timeout.
BeginProc PS_Wait_Response
    xor     ecx, ecx
PS_Wait_Next:
    inc     ecx
    mov     eax, [esi+PS_MP0_C2PMSG_64]
    test    eax, PS_RESPONSE_FLAG
    jnz     short PS_Wait_Done
    cmp     ecx, PS_POLL_MAX
    jb      short PS_Wait_Next
    stc
    ret
PS_Wait_Done:
    clc
    ret
EndProc PS_Wait_Response

; The command buffer is filled. Writes one frame at the PSP's write
; pointer, flushes HDP, advances the pointer and waits for the fence.
; ESI = MP0 page. Returns ECX = fence polls, CF set on timeout.
BeginProc PS_Submit
    push    eax
    push    edx
    push    edi

    ; The frame slot: C2PMSG_67 is in dwords, 16 per frame.
    mov     eax, [esi+PS_MP0_C2PMSG_67]
    and     eax, PS_RING_DWORDS - 1
    mov     edx, eax
    shl     eax, 2
    mov     edi, PSBuf
    add     edi, eax
    push    edi
    push    ecx
    mov     ecx, PS_FRAME_DWORDS
    xor     eax, eax
    cld
    rep     stosd
    pop     ecx
    pop     edi
    ; Command and fence buffer GPU addresses: the ring's plus their offset.
    mov     eax, PSResult[32]
    add     eax, PS_CMD_AT
    mov     [edi+0], eax
    mov     eax, PSResult[36]
    mov     [edi+4], eax
    mov     eax, PSResult[32]
    add     eax, PS_FENCE_AT
    mov     [edi+12], eax
    mov     eax, PSResult[36]
    mov     [edi+16], eax
    inc     PSFence
    mov     eax, PSFence
    mov     [edi+20], eax

    ; hdp_v4_0_flush_hdp: the frame and command reach memory before the
    ; PSP is told.
    mov     edi, PSHdp
    mov     dword ptr [edi+PS_HDP_FLUSH], 0
    mov     eax, [edi+PS_HDP_FLUSH]

    add     edx, PS_FRAME_DWORDS
    and     edx, PS_RING_DWORDS - 1
    mov     [esi+PS_MP0_C2PMSG_67], edx

    ; Wait for the fence, invalidating HDP's read cache each time
    ; (psp_cmd_submit_buf's amdgpu_device_invalidate_hdp).
    xor     ecx, ecx
    mov     edx, PSBuf
PS_Submit_Wait:
    inc     ecx
    mov     edi, PSHdp
    mov     dword ptr [edi+PS_HDP_INVALIDATE], 1
    mov     eax, [edx+PS_FENCE_AT]
    cmp     eax, PSFence
    je      short PS_Submit_Done
    cmp     ecx, PS_FENCE_POLL_MAX
    jb      short PS_Submit_Wait
    pop     edi
    pop     edx
    pop     eax
    stc
    ret
PS_Submit_Done:
    pop     edi
    pop     edx
    pop     eax
    clc
    ret
EndProc PS_Submit

; Zeroes the command buffer (1 KiB, psp_cmd_submit_buf's memset) and
; writes cmd_id = EAX. Returns EDI = the command buffer.
BeginProc PS_Cmd_Begin
    push    eax
    push    ecx
    mov     edi, PSBuf
    add     edi, PS_CMD_AT
    push    edi
    mov     ecx, 400h / 4
    xor     eax, eax
    cld
    rep     stosd
    pop     edi
    pop     ecx
    pop     eax
    mov     [edi+PS_CMD_ID_AT], eax
    ret
EndProc PS_Cmd_Begin

; GFX_CMD_ID_SETUP_TMR (psp_prep_tmr_cmd_buf), for modes 2 and 5. ESI =
; MP0 page. CF set unless the PSP answered status 0.
BeginProc PS_Setup_Tmr
    pushad
    mov     eax, PS_GFX_SETUP_TMR
    call    PS_Cmd_Begin
    mov     eax, PSResult[120]
    mov     [edi+PS_CMD_FIELDS_AT+0], eax
    mov     eax, PSResult[124]
    mov     [edi+PS_CMD_FIELDS_AT+4], eax
    mov     dword ptr [edi+PS_CMD_FIELDS_AT+8], PS_TMR_BYTES
    mov     dword ptr [edi+PS_CMD_FIELDS_AT+12], PS_TMR_VIRT_PHY_ADDR
    mov     eax, PSResult[128]
    mov     [edi+PS_CMD_FIELDS_AT+16], eax
    mov     eax, PSResult[132]
    mov     [edi+PS_CMD_FIELDS_AT+20], eax
    call    PS_Submit
    mov     PSResult[136], ecx
    mov     eax, [esi+PS_MP0_C2PMSG_67]
    mov     PSResult[144], eax
    jnc     short PS_Tmr_Fenced
    or      PSResult[4], PS_ST_TMR_TIMEOUT
    jmp     short PS_Tmr_Failed
PS_Tmr_Fenced:
    mov     edi, PSBuf
    mov     eax, [edi+PS_CMD_AT+PS_RESP_STATUS_AT]
    mov     PSResult[140], eax
    test    eax, eax
    jnz     short PS_Tmr_Failed
    or      PSResult[4], PS_ST_TMR_OK
    popad
    clc
    ret
PS_Tmr_Failed:
    popad
    stc
    ret
EndProc PS_Setup_Tmr

; Mode 2's commands, after a good ring create. ESI = MP0 page.
BeginProc PS_Load_Sdma
    pushad
    call    PS_Setup_Tmr
    jc      PS_Load_Exit

    ; The image, to 73 MiB, then GFX_CMD_ID_LOAD_IP_FW SDMA0
    ; (psp_prep_load_ip_fw_cmd_buf).
    push    esi
    mov     esi, PSFwSource
    mov     edi, PSFw
    mov     ecx, PSFwBytes
    shr     ecx, 2
    cld
    rep     movsd
    pop     esi
    mov     eax, PSFwBytes
    mov     PSResult[148], eax

    mov     eax, PS_GFX_LOAD_IP_FW
    call    PS_Cmd_Begin
    mov     eax, PSResult[32]
    sub     eax, PS_BUF_OFFSET
    mov     edx, PSResult[36]
    sbb     edx, 0
    add     eax, PS_FW_OFFSET
    adc     edx, 0
    mov     [edi+PS_CMD_FIELDS_AT+0], eax
    mov     [edi+PS_CMD_FIELDS_AT+4], edx
    mov     eax, PSFwBytes
    mov     [edi+PS_CMD_FIELDS_AT+8], eax
    mov     dword ptr [edi+PS_CMD_FIELDS_AT+12], PS_FW_TYPE_SDMA0
    call    PS_Submit
    mov     PSResult[152], ecx
    jnc     short PS_Load_Fw_Done
    or      PSResult[4], PS_ST_LOAD_TIMEOUT
    jmp     short PS_Load_Exit
PS_Load_Fw_Done:
    mov     edi, PSBuf
    mov     eax, [edi+PS_CMD_AT+PS_RESP_STATUS_AT]
    mov     PSResult[156], eax
    mov     edx, [edi+PS_CMD_AT+PS_RESP_FW_LO_AT]
    mov     PSResult[160], edx
    mov     edx, [edi+PS_CMD_AT+PS_RESP_FW_HI_AT]
    mov     PSResult[164], edx
    test    eax, eax
    jnz     short PS_Load_Exit
    or      PSResult[4], PS_ST_LOAD_OK

PS_Load_Exit:
    ; SDMA0 afterwards, loaded or not.
    mov     edi, PSSdma
    mov     eax, [edi+PS_SDMA0_UCODE_ADDR]
    mov     PSResult[176], eax
    mov     eax, [edi+PS_SDMA0_STATUS_REG]
    mov     PSResult[180], eax
    mov     eax, [edi+PS_SDMA0_F32_CNTL]
    mov     PSResult[184], eax
    mov     eax, [edi+PS_SDMA0_VERSION]
    mov     PSResult[188], eax
    popad
    ret
EndProc PS_Load_Sdma

; EDI = PSResult offset. Reads PSGcRegs into PSResult from there.
BeginProc PS_Gc_Read
    pushad
    mov     ebx, PSMmio
    mov     esi, OFFSET32 PSGcRegs
    mov     ecx, PS_GC_REG_COUNT
    add     edi, OFFSET32 PSResult
PS_Gc_Read_Next:
    mov     edx, [esi]
    mov     eax, [ebx+edx]
    mov     [edi], eax
    add     esi, 4
    add     edi, 4
    dec     ecx
    jnz     short PS_Gc_Read_Next
    popad
    ret
EndProc PS_Gc_Read

; Mode 5's commands, after a good ring create. ESI = MP0 page. The
; table (header comment) at PSFwSource was checked by PS_Run.
BeginProc PS_Load_Gfx
    pushad
    call    PS_Setup_Tmr
    jc      PS_Gfx_Exit

    mov     eax, PSFwSource
    add     eax, PS_GFX_TABLE_BYTES
    mov     PSGfxSource, eax
    mov     PSGfxIndex, 0

PS_Gfx_Next:
    mov     ebx, PSGfxIndex
    mov     ebp, PSFwSource
    cmp     ebx, [ebp]
    jae     PS_Gfx_All_Loaded

    ; Entry EBX: type at table + 4 + EBX*8, bytes at + 8. The payload to
    ; 73 MiB.
    push    esi
    mov     esi, PSGfxSource
    mov     edi, PSFw
    mov     ecx, [ebp+ebx*8+8]
    shr     ecx, 2
    cld
    rep     movsd
    mov     PSGfxSource, esi
    pop     esi

    ; GFX_CMD_ID_LOAD_IP_FW, as mode 2.
    mov     eax, PS_GFX_LOAD_IP_FW
    call    PS_Cmd_Begin
    mov     eax, PSResult[32]
    sub     eax, PS_BUF_OFFSET
    mov     edx, PSResult[36]
    sbb     edx, 0
    add     eax, PS_FW_OFFSET
    adc     edx, 0
    mov     [edi+PS_CMD_FIELDS_AT+0], eax
    mov     [edi+PS_CMD_FIELDS_AT+4], edx
    mov     eax, [ebp+ebx*8+8]
    mov     [edi+PS_CMD_FIELDS_AT+8], eax
    mov     eax, [ebp+ebx*8+4]
    mov     [edi+PS_CMD_FIELDS_AT+12], eax
    call    PS_Submit
    mov     PSResult[PS_R_GFX_POLLS+ebx*4], ecx
    jnc     short PS_Gfx_Fenced
    or      PSResult[4], PS_ST_LOAD_TIMEOUT
    jmp     short PS_Gfx_Exit
PS_Gfx_Fenced:
    mov     edi, PSBuf
    mov     eax, [edi+PS_CMD_AT+PS_RESP_STATUS_AT]
    mov     PSResult[PS_R_GFX_STATUS+ebx*4], eax
    test    eax, eax
    jnz     short PS_Gfx_Exit
    inc     ebx
    mov     PSGfxIndex, ebx
    mov     PSResult[PS_R_GFX_LOADED], ebx
    jmp     PS_Gfx_Next

PS_Gfx_All_Loaded:
    or      PSResult[4], PS_ST_GFX_LOADED
PS_Gfx_Exit:
    popad
    ret
EndProc PS_Load_Gfx

; Mode 6 (header comment). EBX = BAR5 mapping. Results at PS_R_CP:
; +0 polls, +4 SCRATCH_REG0 after, +8 CP_RB0_RPTR, +12 the read-pointer
; writeback, +16 GRBM_STATUS, +20 CP_STAT, +24 CP_ME_CNTL running,
; +28 RLC_CNTL, +32 CP_RB0_CNTL read back, +36 CP_ME_CNTL re-halted,
; +40 RLC_STAT, +44 CP_RB0_BASE read back.
; Mode 6's switched steps (header comment), EBX = BAR5 mapping, ESI = MP0
; page. Results at PS_R_CP_STEPS: +0 GB_ADDR_CONFIG before, +4 after,
; +8 GRBM_CNTL after, +12 SH_MEM_CONFIG after, +16 RLC_CNTL after.
BeginProc PS_Cp_Steps
    pushad
    mov     eax, PSCpFlags
    mov     PSResult[PS_R_CP_FLAGS], eax
    mov     eax, [ebx+PS_GC_GB_ADDR_CONFIG]
    mov     PSResult[PS_R_CP_STEPS+0], eax
    mov     eax, [ebx+PS_GC_GRBM_GFX_INDEX]
    mov     PSResult[PS_R_CP_GFX_INDEX], eax
    mov     eax, [ebx+PS_GC_VM_L2_FAULT_STATUS]
    mov     PSResult[PS_R_CP_FAULT_BEFORE], eax

    ; bcast: GRBM_GFX_INDEX back to broadcast, as Linux leaves it after
    ; every amdgpu_gfx_select_se_sh.
    test    PSCpFlags, PS_CPF_BROADCAST
    jz      short PS_Cp_Steps_Hub
    mov     dword ptr [ebx+PS_GC_GRBM_GFX_INDEX], PS_GRBM_BROADCAST

PS_Cp_Steps_Hub:
    test    PSCpFlags, PS_CPF_HUB
    jz      short PS_Cp_Steps_Golden
    call    PS_Cp_Hub

PS_Cp_Steps_Golden:
    test    PSCpFlags, PS_CPF_GOLDEN
    jz      short PS_Cp_Steps_Constants
    ; soc15_program_register_sequence: an all-ones and-mask writes the
    ; value; otherwise clear the mask's bits and OR in value AND mask.
    mov     edi, OFFSET32 PSCpGolden
    mov     ecx, PS_CP_GOLDEN_COUNT
PS_Cp_Golden_Next:
    mov     edx, [edi]
    mov     eax, [edi+8]
    cmp     dword ptr [edi+4], 0ffffffffh
    je      short PS_Cp_Golden_Write
    mov     ebp, [edi+4]
    and     eax, ebp
    not     ebp
    and     ebp, [ebx+edx]
    or      eax, ebp
PS_Cp_Golden_Write:
    mov     [ebx+edx], eax
    add     edi, 12
    dec     ecx
    jnz     short PS_Cp_Golden_Next

PS_Cp_Steps_Constants:
    test    PSCpFlags, PS_CPF_CONSTANTS
    jz      short PS_Cp_Steps_Csb
    mov     eax, [ebx+PS_GC_GRBM_CNTL]
    or      eax, PS_GRBM_READ_TIMEOUT
    mov     [ebx+PS_GC_GRBM_CNTL], eax
    mov     dword ptr [ebx+PS_GC_SH_MEM_CONFIG], PS_SH_MEM_UNALIGNED
    mov     dword ptr [ebx+PS_GC_SH_MEM_BASES], 0

PS_Cp_Steps_Csb:
    ; csb: gfx_v9_0_init_csb, the clear-state stream in the carve-out and
    ; the RLC's CSIB pointed at it (address low dword-aligned, length in
    ; dwords as amdgpu_gfx_rlc_init_csb's clear_state_size).
    test    PSCpFlags, PS_CPF_CSB
    jz      short PS_Cp_Steps_Rlc
    push    esi
    mov     esi, OFFSET32 PSCsb
    mov     edi, PSCp
    add     edi, PS_CP_CSB_AT
    mov     ecx, PS_CSB_DWORDS
    cld
    rep     movsd
    pop     esi
    mov     edi, PSHdp
    mov     dword ptr [edi+PS_HDP_FLUSH], 0
    mov     eax, [edi+PS_HDP_FLUSH]
    mov     eax, PS_CP_OFFSET + PS_CP_CSB_AT
    call    PS_Gpu
    mov     [ebx+PS_GC_RLC_CSIB_ADDR_HI], edx
    and     eax, NOT 3
    mov     [ebx+PS_GC_RLC_CSIB_ADDR_LO], eax
    mov     dword ptr [ebx+PS_GC_RLC_CSIB_LENGTH], PS_CSB_DWORDS

PS_Cp_Steps_Rlc:
    test    PSCpFlags, PS_CPF_RLC_RESTART
    jz      short PS_Cp_Steps_Done
    mov     eax, [ebx+PS_GC_RLC_CNTL]
    and     eax, NOT PS_RLC_ENABLE_F32
    mov     [ebx+PS_GC_RLC_CNTL], eax
    call    PS_Settle
    mov     dword ptr [ebx+PS_GC_RLC_CGCG_CGLS], 0
    mov     eax, [ebx+PS_GC_RLC_CNTL]
    or      eax, PS_RLC_ENABLE_F32
    mov     [ebx+PS_GC_RLC_CNTL], eax
    call    PS_Settle

PS_Cp_Steps_Done:
    mov     eax, [ebx+PS_GC_GB_ADDR_CONFIG]
    mov     PSResult[PS_R_CP_STEPS+4], eax
    mov     eax, [ebx+PS_GC_GRBM_CNTL]
    mov     PSResult[PS_R_CP_STEPS+8], eax
    mov     eax, [ebx+PS_GC_SH_MEM_CONFIG]
    mov     PSResult[PS_R_CP_STEPS+12], eax
    mov     eax, [ebx+PS_GC_RLC_CNTL]
    mov     PSResult[PS_R_CP_STEPS+16], eax
    popad
    ret
EndProc PS_Cp_Steps

; hub (header comment): gfxhub_v1_0_gart_enable for VMID 0, then
; gmc_v9_0_flush_gpu_tlb's MMIO invalidation of VMID 0 on engine 17.
; EBX = BAR5 mapping. The system aperture and AGP registers are left as
; found: the aperture already holds Linux's Renoir values (low F4_0000_0000
; >> 18, high the carve-out's end >> 18 plus one, the Raven2 workaround)
; and AGP is unused here. Context 0's GART is 2 MiB at GPU address 0,
; where amdgpu_gmc_gart_location's best fit puts it below the carve-out;
; its page table is the zeroed page at PS_CP_ZERO_AT (512 invalid PTEs),
; and nothing here addresses that range. The same page is the system
; aperture's default page and the protection-fault page, which Linux
; points at its scratch and dummy pages. VMIDs 1-15 are not set up.
BeginProc PS_Cp_Hub
    pushad

    ; init_gart_aperture_regs. A page table in VRAM is given by its system
    ; physical address (gmc_v9_0_get_vm_pde's amdgpu_gmc_vram_mc2pa) with
    ; AMDGPU_PTE_VALID (amdgpu_gmc_pd_addr).
    mov     eax, PS_CP_OFFSET + PS_CP_ZERO_AT
    call    PS_Sys
    mov     ecx, eax
    or      ecx, PS_PTE_VALID
    mov     [ebx+PS_GC_VM_CTX0_PT_BASE_LO], ecx
    mov     [ebx+PS_GC_VM_CTX0_PT_BASE_HI], edx
    mov     dword ptr [ebx+PS_GC_VM_CTX0_PT_START_LO], 0
    mov     dword ptr [ebx+PS_GC_VM_CTX0_PT_START_HI], 0
    mov     dword ptr [ebx+PS_GC_VM_CTX0_PT_END_LO], PS_GART_LAST_PAGE
    mov     dword ptr [ebx+PS_GC_VM_CTX0_PT_END_HI], 0
    mov     ecx, [ebx+PS_GC_VM_CTX0_PT_BASE_LO]
    mov     PSResult[PS_R_CP_HUB_PT_BASE], ecx

    ; init_system_aperture_regs' default page and protection-fault page,
    ; in 4 KiB units: bits 43:12 low, 63:44 high.
    shrd    eax, edx, 12
    shr     edx, 12
    mov     [ebx+PS_GC_MC_VM_DEFAULT_LSB], eax
    mov     [ebx+PS_GC_MC_VM_DEFAULT_MSB], edx
    mov     [ebx+PS_GC_VM_L2_FAULT_DEF_LO], eax
    mov     [ebx+PS_GC_VM_L2_FAULT_DEF_HI], edx
    mov     eax, [ebx+PS_GC_VM_L2_FAULT_CNTL2]
    or      eax, PS_FAULT_PTE_READ_RETRY
    mov     [ebx+PS_GC_VM_L2_FAULT_CNTL2], eax

    ; init_tlb_regs: L1 TLB on, SYSTEM_ACCESS_MODE 3, advanced driver
    ; model, unmapped system-aperture access 0, MTYPE_UC, ATC_EN.
    mov     eax, [ebx+PS_GC_MC_VM_MX_L1_TLB]
    and     eax, NOT (PS_TLB_UNMAPPED_ACCESS OR PS_TLB_MTYPE_MASK OR PS_TLB_ACCESS_MODE_MASK)
    or      eax, PS_TLB_ENABLE_L1 OR PS_TLB_ACCESS_MODE_MASK OR PS_TLB_ADVANCED_MODEL OR PS_TLB_MTYPE_MASK OR PS_TLB_ATC_EN
    mov     [ebx+PS_GC_MC_VM_MX_L1_TLB], eax

    ; init_cache_regs: the L2 on (found off), fragment processing,
    ; identity access mode 1; then invalidate all, CNTL3 and CNTL4.
    mov     eax, [ebx+PS_GC_VM_L2_CNTL]
    and     eax, NOT (PS_L2_PDE0_TAG_MODE OR PS_L2_PDE_FAULT_CLASS OR PS_L2_ID_ACCESS_MASK OR PS_L2_ID_FRAGMENT_MASK)
    or      eax, PS_L2_ENABLE_CACHE OR PS_L2_FRAGMENT OR PS_L2_ID_ACCESS_1
    mov     [ebx+PS_GC_VM_L2_CNTL], eax
    mov     eax, [ebx+PS_GC_VM_L2_CNTL2]
    or      eax, PS_L2_INVALIDATE_ALL
    mov     [ebx+PS_GC_VM_L2_CNTL2], eax
    mov     dword ptr [ebx+PS_GC_VM_L2_CNTL3], PS_L2_CNTL3_VALUE
    mov     dword ptr [ebx+PS_GC_VM_L2_CNTL4], PS_L2_CNTL4_VALUE

    ; enable_system_domain: context 0 on, depth 0, block size 0, no retry.
    mov     eax, [ebx+PS_GC_VM_CTX0_CNTL]
    and     eax, NOT (PS_CTX_DEPTH_MASK OR PS_CTX_BLOCK_MASK OR PS_CTX_RETRY)
    or      eax, PS_CTX_ENABLE
    mov     [ebx+PS_GC_VM_CTX0_CNTL], eax

    ; disable_identity_aperture.
    mov     dword ptr [ebx+PS_GC_VM_L2_ID_LOW_LO], 0ffffffffh
    mov     dword ptr [ebx+PS_GC_VM_L2_ID_LOW_HI], 0fh
    mov     dword ptr [ebx+PS_GC_VM_L2_ID_HIGH_LO], 0
    mov     dword ptr [ebx+PS_GC_VM_L2_ID_HIGH_HI], 0
    mov     dword ptr [ebx+PS_GC_VM_L2_ID_PHYS_LO], 0
    mov     dword ptr [ebx+PS_GC_VM_L2_ID_PHYS_HI], 0

    ; program_invalidation: every engine's range the whole space.
    xor     ecx, ecx
PS_Hub_Range_Next:
    mov     dword ptr [ebx+ecx*8+PS_GC_VM_INV_ENG0_RANGE_LO], PS_INV_RANGE_LO
    mov     dword ptr [ebx+ecx*8+PS_GC_VM_INV_ENG0_RANGE_HI], PS_INV_RANGE_HI
    inc     ecx
    cmp     ecx, PS_INV_ENGINES
    jb      short PS_Hub_Range_Next

    ; gmc_v9_0_flush_gpu_tlb(vmid 0, GFXHUB, flush type 0) by MMIO: the
    ; request on engine 17, then its ACK bit for VMID 0.
    mov     dword ptr [ebx+PS_GC_VM_INV_ENG17_REQ], PS_INV_REQ_VMID0
    xor     ecx, ecx
PS_Hub_Ack_Wait:
    inc     ecx
    mov     eax, [ebx+PS_GC_VM_INV_ENG17_ACK]
    test    eax, PS_INV_ACK_VMID0
    jnz     short PS_Hub_Acked
    cmp     ecx, PS_POLL_MAX
    jb      short PS_Hub_Ack_Wait
PS_Hub_Acked:
    mov     PSResult[PS_R_CP_HUB_POLLS], ecx
    mov     PSResult[PS_R_CP_HUB_ACK], eax
    popad
    ret
EndProc PS_Cp_Hub

BeginProc PS_Cp_Test
    pushad
    mov     ebx, PSMmio
    mov     esi, PSMp0

    ; The ring, slots and clear-state buffer zeroed first (csb's step
    ; then fills its buffer).
    mov     edi, PSCp
    mov     ecx, PS_CP_BYTES / 4
    xor     eax, eax
    cld
    rep     stosd
    call    PS_Cp_Steps

    ; The program (PSCpHead or PSCsb, then PSCpTail), then one NOP over
    ; the rest of PSCpRingDwords; EBP = dwords written.
    mov     edi, PSCp
    push    esi
    test    PSCpFlags, PS_CPF_CSB
    jnz     short PS_Cp_Head_Csb
    mov     esi, OFFSET32 PSCpHead
    mov     ecx, PS_CP_HEAD_DWORDS
    mov     ebp, PS_CP_HEAD_DWORDS + PS_CP_TAIL_DWORDS
    mov     PSCpRingDwords, PS_CP_RING_SHORT
    jmp     short PS_Cp_Head_Copy
PS_Cp_Head_Csb:
    mov     esi, OFFSET32 PSCsb
    mov     ecx, PS_CSB_DWORDS
    mov     ebp, PS_CSB_DWORDS + PS_CP_TAIL_DWORDS
    mov     PSCpRingDwords, PS_CP_RING_LONG
PS_Cp_Head_Copy:
    rep     movsd
    mov     esi, OFFSET32 PSCpTail
    mov     ecx, PS_CP_TAIL_DWORDS
    rep     movsd
    pop     esi
    ; NOP count n: the packet is n + 2 dwords.
    mov     eax, PSCpRingDwords
    sub     eax, ebp
    sub     eax, 2
    shl     eax, 16
    or      eax, PS_PKT3_NOP
    mov     [edi], eax

    ; gfx_v9_0_cp_gfx_resume.
    mov     dword ptr [ebx+PS_GC_CP_RB_WPTR_DELAY], 0
    mov     dword ptr [ebx+PS_GC_CP_RB_VMID], 0
    mov     dword ptr [ebx+PS_GC_CP_RB0_CNTL], PS_CP_RB0_CNTL_VALUE
    mov     dword ptr [ebx+PS_GC_CP_RB0_WPTR], 0
    mov     dword ptr [ebx+PS_GC_CP_RB0_WPTR_HI], 0
    mov     eax, PS_CP_OFFSET + PS_CP_RPTR_AT
    call    PS_Gpu
    mov     [ebx+PS_GC_CP_RB0_RPTR_ADDR], eax
    and     edx, PS_RPTR_ADDR_HI_MASK
    mov     [ebx+PS_GC_CP_RB0_RPTR_ADDR_HI], edx
    mov     eax, PS_CP_OFFSET + PS_CP_WPTR_AT
    call    PS_Gpu
    mov     [ebx+PS_GC_CP_RB_WPTR_POLL_LO], eax
    mov     [ebx+PS_GC_CP_RB_WPTR_POLL_HI], edx
    call    PS_Settle
    mov     dword ptr [ebx+PS_GC_CP_RB0_CNTL], PS_CP_RB0_CNTL_VALUE
    mov     eax, PS_CP_OFFSET
    call    PS_Gpu
    shrd    eax, edx, 8
    shr     edx, 8
    mov     [ebx+PS_GC_CP_RB0_BASE], eax
    mov     [ebx+PS_GC_CP_RB0_BASE_HI], edx
    mov     eax, [ebx+PS_GC_CP_RB_DOORBELL]
    and     eax, NOT PS_CP_DOORBELL_EN
    mov     [ebx+PS_GC_CP_RB_DOORBELL], eax
    mov     eax, [ebx+PS_GC_CP_RB0_CNTL]
    mov     PSResult[PS_R_CP+32], eax
    mov     eax, [ebx+PS_GC_CP_RB0_BASE]
    mov     PSResult[PS_R_CP+44], eax

    ; gfx_v9_0_cp_gfx_start, up to the ring's contents.
    mov     dword ptr [ebx+PS_GC_CP_MAX_CONTEXT], PS_CP_MAX_CONTEXT_VALUE
    mov     dword ptr [ebx+PS_GC_CP_DEVICE_ID], 1
    mov     eax, [ebx+PS_GC_CP_ME_CNTL]
    and     eax, NOT PS_CP_HALTS
    mov     [ebx+PS_GC_CP_ME_CNTL], eax
    call    PS_Settle
    mov     eax, [ebx+PS_GC_CP_ME_CNTL]
    mov     PSResult[PS_R_CP+24], eax
    mov     eax, [ebx+PS_GC_RLC_CNTL]
    mov     PSResult[PS_R_CP+28], eax

    ; mec: gfx_v9_0_cp_compute_enable(true), as kcq_resume does before
    ; Linux's ring test.
    mov     eax, [ebx+PS_GC_CP_MEC_CNTL]
    mov     PSResult[PS_R_CP_MEC_BEFORE], eax
    test    PSCpFlags, PS_CPF_MEC
    jz      short PS_Cp_Ring_Test
    mov     dword ptr [ebx+PS_GC_CP_MEC_CNTL], 0
    call    PS_Settle
    mov     eax, [ebx+PS_GC_CP_MEC_CNTL]
    mov     PSResult[PS_R_CP_MEC_RUNNING], eax

PS_Cp_Ring_Test:

    ; gfx_v9_0_ring_test_ring.
    mov     dword ptr [ebx+PS_GC_SCRATCH_REG0], PS_SCRATCH_BEFORE
    mov     edi, PSHdp
    mov     dword ptr [edi+PS_HDP_FLUSH], 0
    mov     eax, [edi+PS_HDP_FLUSH]
    mov     eax, PSCpRingDwords
    mov     [ebx+PS_GC_CP_RB0_WPTR], eax
    mov     dword ptr [ebx+PS_GC_CP_RB0_WPTR_HI], 0
    xor     ecx, ecx
PS_Cp_Wait:
    inc     ecx
    mov     eax, [ebx+PS_GC_SCRATCH_REG0]
    cmp     eax, PS_SCRATCH_VALUE
    je      short PS_Cp_Ran
    cmp     ecx, PS_CP_POLL_MAX
    jb      short PS_Cp_Wait
    or      PSResult[4], PS_ST_CP_TIMEOUT
    jmp     short PS_Cp_Read
PS_Cp_Ran:
    or      PSResult[4], PS_ST_CP_RAN
PS_Cp_Read:
    mov     PSResult[PS_R_CP+0], ecx
    mov     eax, [ebx+PS_GC_SCRATCH_REG0]
    mov     PSResult[PS_R_CP+4], eax
    mov     eax, [ebx+PS_GC_CP_RB0_RPTR]
    mov     PSResult[PS_R_CP+8], eax
    mov     edi, PSHdp
    mov     dword ptr [edi+PS_HDP_INVALIDATE], 1
    mov     edi, PSCp
    mov     eax, [edi+PS_CP_RPTR_AT]
    mov     PSResult[PS_R_CP+12], eax
    mov     eax, [ebx+PS_GC_GRBM_STATUS]
    mov     PSResult[PS_R_CP+16], eax
    mov     eax, [ebx+PS_GC_CP_STAT]
    mov     PSResult[PS_R_CP+20], eax
    mov     eax, [ebx+PS_GC_RLC_STAT]
    mov     PSResult[PS_R_CP+40], eax
    ; What the CP is waiting on, before the halt changes it.
    push    esi
    mov     esi, OFFSET32 PSCpStallRegs
    mov     edi, OFFSET32 PSResult + PS_R_CP_STALL
    mov     ecx, PS_CP_STALL_COUNT
PS_Cp_Stall_Next:
    mov     edx, [esi]
    mov     eax, [ebx+edx]
    mov     [edi], eax
    add     esi, 4
    add     edi, 4
    dec     ecx
    jnz     short PS_Cp_Stall_Next
    pop     esi
    ; Whether a GFXHUB translation faulted: protection-fault status, its
    ; address (4 KiB page, low and high), VM_L2_STATUS.
    mov     eax, [ebx+PS_GC_VM_L2_FAULT_STATUS]
    mov     PSResult[PS_R_CP_FAULT+0], eax
    mov     eax, [ebx+PS_GC_VM_L2_FAULT_ADDR_LO]
    mov     PSResult[PS_R_CP_FAULT+4], eax
    mov     eax, [ebx+PS_GC_VM_L2_FAULT_ADDR_HI]
    mov     PSResult[PS_R_CP_FAULT+8], eax
    mov     eax, [ebx+PS_GC_VM_L2_STATUS]
    mov     PSResult[PS_R_CP_FAULT+12], eax

    ; CE, PFP and ME halted again, as found; the MEC as found.
    mov     eax, [ebx+PS_GC_CP_ME_CNTL]
    or      eax, PS_CP_HALTS
    mov     [ebx+PS_GC_CP_ME_CNTL], eax
    mov     eax, [ebx+PS_GC_CP_ME_CNTL]
    mov     PSResult[PS_R_CP+36], eax
    test    PSCpFlags, PS_CPF_MEC
    jz      short PS_Cp_Halted
    mov     eax, PSResult[PS_R_CP_MEC_BEFORE]
    mov     [ebx+PS_GC_CP_MEC_CNTL], eax
PS_Cp_Halted:
    popad
    ret
EndProc PS_Cp_Test

; Mode 5's table at PSFwSource, against PSFwBytes: a count of 1 to 12,
; every size non-zero and whole dwords, and the payloads exactly filling
; the image area after the table. CF set if not.
BeginProc PS_Check_Table
    pushad
    mov     eax, PSFwBytes
    cmp     eax, PS_GFX_TABLE_BYTES
    jb      short PS_Table_Bad
    sub     eax, PS_GFX_TABLE_BYTES
    mov     ebp, PSFwSource
    mov     ecx, [ebp]
    test    ecx, ecx
    jz      short PS_Table_Bad
    cmp     ecx, PS_GFX_MAX_ENTRIES
    ja      short PS_Table_Bad
    xor     edx, edx
    xor     ebx, ebx
PS_Table_Next:
    mov     edi, [ebp+ebx*8+8]
    test    edi, edi
    jz      short PS_Table_Bad
    test    edi, 3
    jnz     short PS_Table_Bad
    cmp     edi, PS_FW_MAX
    ja      short PS_Table_Bad
    add     edx, edi
    inc     ebx
    cmp     ebx, ecx
    jb      short PS_Table_Next
    cmp     edx, eax
    jne     short PS_Table_Bad
    popad
    clc
    ret
PS_Table_Bad:
    or      PSResult[4], PS_ST_TABLE_INVALID
    popad
    stc
    ret
EndProc PS_Check_Table

; EAX = an offset in the carve-out. Returns EDX:EAX = its GPU address.
BeginProc PS_Gpu
    mov     edx, PSSdGpuHi
    add     eax, PSSdGpuLo
    adc     edx, 0
    ret
EndProc PS_Gpu

; EAX = carve-out offset. Returns EDX:EAX = its system physical address,
; MC_VM_FB_OFFSET << 24 plus the offset (amdgpu_gmc_vram_mc2pa), from
; MMHUB's FB_OFFSET as PS_Run read and checked it (result dword 29).
BeginProc PS_Sys
    push    ecx
    mov     ecx, eax
    mov     eax, PSResult[116]
    mov     edx, eax
    shr     edx, 8
    shl     eax, 24
    add     eax, ecx
    adc     edx, 0
    pop     ecx
    ret
EndProc PS_Sys

; EDI = write position in the SDMA ring, EAX = carve-out offset. Stores
; the GPU address low then high.
BeginProc PS_Put_Address
    push    edx
    call    PS_Gpu
    stosd
    mov     eax, edx
    stosd
    pop     edx
    ret
EndProc PS_Put_Address

; The SDMA0 test (header comment). Needs the BAR5 pages, the two carve-out
; maps and PSSdGpuLo/Hi.
BeginProc PS_Sdma_Test
    pushad
    mov     ebx, PSSdma
    mov     eax, [ebx+PS_SDMA0_STATUS_REG]
    mov     PSResult[192], eax

    ; Zero the ring and slots, the fill and destination blocks; write the
    ; source pattern (byte n = n mod 256).
    cld
    mov     edi, PSSd
    mov     ecx, PS_SD_BYTES / 4
    xor     eax, eax
    rep     stosd
    mov     edi, PSData
    add     edi, PS_FILL_AT
    mov     ecx, PS_BLOCK_BYTES / 4
    rep     stosd
    mov     edi, PSData
    add     edi, PS_DST_AT
    mov     ecx, PS_BLOCK_BYTES / 4
    rep     stosd
    mov     edi, PSData
    add     edi, PS_SRC_AT
    mov     ecx, PS_BLOCK_BYTES / 4
    mov     eax, 03020100h
PS_Sdma_Pattern:
    stosd
    add     eax, 04040404h
    dec     ecx
    jnz     short PS_Sdma_Pattern

    ; The program.
    mov     edi, PSSd
    mov     eax, PS_OP_WRITE
    stosd
    mov     eax, PS_SD_OFFSET + PS_SD_WRITE_AT
    call    PS_Put_Address
    xor     eax, eax                    ; one dword (count - 1)
    stosd
    mov     eax, PS_WRITE_VALUE
    stosd

    mov     eax, PS_OP_CONST_FILL
    stosd
    mov     eax, PS_DATA_OFFSET + PS_FILL_AT
    call    PS_Put_Address
    mov     eax, PS_FILL_VALUE
    stosd
    mov     eax, PS_BLOCK_BYTES - 1
    stosd

    mov     eax, PS_OP_COPY_LINEAR
    stosd
    mov     eax, PS_BLOCK_BYTES - 1
    stosd
    xor     eax, eax                    ; no endian swap
    stosd
    mov     eax, PS_DATA_OFFSET + PS_SRC_AT
    call    PS_Put_Address
    mov     eax, PS_DATA_OFFSET + PS_DST_AT
    call    PS_Put_Address

    mov     eax, PS_OP_FENCE
    stosd
    mov     eax, PS_SD_OFFSET + PS_SD_FENCE_AT
    call    PS_Put_Address
    mov     eax, PS_FENCE_VALUE
    stosd
    ; Dwords 21-23 stay zero: NOPs.

    ; The ring and data reach memory before the engine looks.
    mov     edi, PSHdp
    mov     dword ptr [edi+PS_HDP_FLUSH], 0
    mov     eax, [edi+PS_HDP_FLUSH]

    ; sdma_v4_0_init_golden_registers (soc15_program_register_sequence:
    ; an all-ones mask writes the value, else read, clear the mask, OR in
    ; value AND mask).
    mov     esi, OFFSET32 PSGolden
    mov     ecx, PS_GOLDEN_COUNT
PS_Sdma_Golden:
    mov     edx, [esi]
    mov     eax, [esi+8]
    cmp     dword ptr [esi+4], 0ffffffffh
    je      short PS_Sdma_Golden_Write
    mov     edi, [esi+4]
    and     eax, edi
    not     edi
    and     edi, [ebx+edx]
    or      eax, edi
PS_Sdma_Golden_Write:
    mov     [ebx+edx], eax
    add     esi, 12
    dec     ecx
    jnz     short PS_Sdma_Golden

    ; sdma_v4_0_start / gfx_resume for SDMA0's gfx ring.
    mov     dword ptr [ebx+PS_SDMA0_SEM_WAIT_FAIL], 0
    mov     eax, [ebx+PS_SDMA0_GFX_RB_CNTL]
    and     eax, NOT (PS_RB_SIZE_MASK OR PS_RB_ENABLE)
    or      eax, PS_RB_SIZE_1024 OR PS_RPTR_WRITEBACK
    mov     [ebx+PS_SDMA0_GFX_RB_CNTL], eax
    mov     esi, eax
    xor     eax, eax
    mov     [ebx+PS_SDMA0_GFX_RB_RPTR], eax
    mov     [ebx+PS_SDMA0_GFX_RB_RPTR_HI], eax
    mov     [ebx+PS_SDMA0_GFX_RB_WPTR], eax
    mov     [ebx+PS_SDMA0_GFX_RB_WPTR_HI], eax
    mov     eax, PS_SD_OFFSET + PS_SD_RPTR_AT
    call    PS_Gpu
    mov     [ebx+PS_SDMA0_GFX_RPTR_ADDR_HI], edx
    and     eax, NOT 3
    mov     [ebx+PS_SDMA0_GFX_RPTR_ADDR_LO], eax
    mov     eax, PS_SD_OFFSET
    call    PS_Gpu
    shrd    eax, edx, 8                 ; ring >> 8
    shr     edx, 8                      ; ring >> 40
    mov     [ebx+PS_SDMA0_GFX_RB_BASE], eax
    mov     [ebx+PS_SDMA0_GFX_RB_BASE_HI], edx
    mov     dword ptr [ebx+PS_SDMA0_GFX_MINOR_PTR], 1
    mov     eax, [ebx+PS_SDMA0_GFX_DOORBELL]
    and     eax, NOT PS_DOORBELL_ENABLE
    mov     [ebx+PS_SDMA0_GFX_DOORBELL], eax
    xor     eax, eax
    mov     [ebx+PS_SDMA0_GFX_RB_WPTR], eax
    mov     [ebx+PS_SDMA0_GFX_RB_WPTR_HI], eax
    mov     dword ptr [ebx+PS_SDMA0_GFX_MINOR_PTR], 0
    mov     eax, [ebx+PS_SDMA0_GFX_WPTR_POLL]
    and     eax, NOT PS_POLL_ENABLE
    mov     [ebx+PS_SDMA0_GFX_WPTR_POLL], eax
    mov     eax, esi
    or      eax, PS_RB_ENABLE
    mov     [ebx+PS_SDMA0_GFX_RB_CNTL], eax
    mov     PSResult[196], eax
    mov     eax, [ebx+PS_SDMA0_GFX_IB_CNTL]
    or      eax, PS_IB_ENABLE
    mov     [ebx+PS_SDMA0_GFX_IB_CNTL], eax
    mov     eax, [ebx+PS_SDMA0_CNTL]
    or      eax, PS_UTC_L1_ENABLE
    mov     [ebx+PS_SDMA0_CNTL], eax
    mov     eax, [ebx+PS_SDMA0_F32_CNTL]
    and     eax, NOT PS_F32_HALT
    mov     [ebx+PS_SDMA0_F32_CNTL], eax
    mov     eax, [ebx+PS_SDMA0_F32_CNTL]
    mov     PSResult[240], eax

    ; Go: the write pointer in bytes.
    mov     dword ptr [ebx+PS_SDMA0_GFX_RB_WPTR], PS_PROGRAM_DWORDS * 4
    mov     dword ptr [ebx+PS_SDMA0_GFX_RB_WPTR_HI], 0

    ; Wait for the fence.
    mov     esi, PSSd
    mov     edi, PSHdp
    xor     ecx, ecx
PS_Sdma_Wait:
    inc     ecx
    mov     dword ptr [edi+PS_HDP_INVALIDATE], 1
    cmp     dword ptr [esi+PS_SD_FENCE_AT], PS_FENCE_VALUE
    je      short PS_Sdma_Fenced
    cmp     ecx, PS_FENCE_POLL_MAX
    jb      short PS_Sdma_Wait
    or      PSResult[4], PS_ST_SDMA_TIMEOUT
PS_Sdma_Fenced:
    mov     PSResult[200], ecx
    mov     dword ptr [edi+PS_HDP_INVALIDATE], 1
    mov     eax, [esi+PS_SD_WRITE_AT]
    mov     PSResult[204], eax
    mov     eax, [esi+PS_SD_FENCE_AT]
    mov     PSResult[208], eax
    mov     eax, [esi+PS_SD_RPTR_AT]
    mov     PSResult[244], eax

    ; The fill: every dword 5A5A5A5Ah.
    mov     esi, PSData
    add     esi, PS_FILL_AT
    mov     ecx, PS_BLOCK_BYTES / 4
    xor     edx, edx
PS_Sdma_Fill_Check:
    lodsd
    cmp     eax, PS_FILL_VALUE
    je      short PS_Sdma_Fill_Next
    test    edx, edx
    jnz     short PS_Sdma_Fill_Count
    mov     PSResult[216], eax
PS_Sdma_Fill_Count:
    inc     edx
PS_Sdma_Fill_Next:
    dec     ecx
    jnz     short PS_Sdma_Fill_Check
    mov     PSResult[212], edx

    ; The copy: destination equal to source.
    mov     esi, PSData
    add     esi, PS_SRC_AT
    mov     edi, PSData
    add     edi, PS_DST_AT
    mov     ecx, PS_BLOCK_BYTES / 4
    xor     edx, edx
PS_Sdma_Copy_Check:
    mov     eax, [edi]
    cmp     eax, [esi]
    je      short PS_Sdma_Copy_Next
    test    edx, edx
    jnz     short PS_Sdma_Copy_Count
    mov     PSResult[224], eax
PS_Sdma_Copy_Count:
    inc     edx
PS_Sdma_Copy_Next:
    add     esi, 4
    add     edi, 4
    dec     ecx
    jnz     short PS_Sdma_Copy_Check
    mov     PSResult[220], edx

    mov     eax, [ebx+PS_SDMA0_GFX_RB_RPTR]
    mov     PSResult[228], eax
    mov     eax, [ebx+PS_SDMA0_GFX_RB_WPTR]
    mov     PSResult[232], eax
    mov     eax, [ebx+PS_SDMA0_STATUS_REG]
    mov     PSResult[236], eax
    mov     eax, [ebx+PS_SDMA0_GFX_CTX_STATUS]
    mov     PSResult[248], eax

    or      PSResult[4], PS_ST_SDMA_RAN
    cmp     PSResult[204], PS_WRITE_VALUE
    jne     short PS_Sdma_Stop
    cmp     PSResult[208], PS_FENCE_VALUE
    jne     short PS_Sdma_Stop
    cmp     PSResult[212], 0
    jne     short PS_Sdma_Stop
    cmp     PSResult[220], 0
    jne     short PS_Sdma_Stop
    or      PSResult[4], PS_ST_SDMA_EXACT

PS_Sdma_Stop:
    ; sdma_v4_0_gfx_enable(false), then halt: as the probe found it.
    mov     eax, [ebx+PS_SDMA0_GFX_RB_CNTL]
    and     eax, NOT PS_RB_ENABLE
    mov     [ebx+PS_SDMA0_GFX_RB_CNTL], eax
    mov     eax, [ebx+PS_SDMA0_GFX_IB_CNTL]
    and     eax, NOT PS_IB_ENABLE
    mov     [ebx+PS_SDMA0_GFX_IB_CNTL], eax
    mov     eax, [ebx+PS_SDMA0_F32_CNTL]
    or      eax, PS_F32_HALT
    mov     [ebx+PS_SDMA0_F32_CNTL], eax
    mov     eax, [ebx+PS_SDMA0_F32_CNTL]
    mov     PSResult[252], eax
    popad
    ret
EndProc PS_Sdma_Test

BeginProc PS_Run
    pushad

    mov     eax, PSMode
    mov     PSResult[112], eax
    cmp     eax, 1
    je      short PS_Run_Mode_Ok
    cmp     eax, 4
    je      short PS_Run_Mode_Ok
    cmp     eax, 6
    je      short PS_Run_Mode_Ok
    cmp     eax, 2
    je      short PS_Run_Check_Image
    cmp     eax, 3
    je      short PS_Run_Check_Image
    cmp     eax, 5
    je      short PS_Run_Check_Image
    or      PSResult[4], PS_ST_MODE_INVALID
    jmp     PS_Run_Done
PS_Run_Check_Image:
    mov     eax, PSFwBytes
    test    eax, eax
    jz      short PS_Run_Bad_Image
    cmp     eax, PS_FW_MAX
    ja      short PS_Run_Bad_Image
    test    eax, 3
    jnz     short PS_Run_Bad_Image
    cmp     PSMode, 5
    jne     short PS_Run_Mode_Ok
    call    PS_Check_Table
    jnc     short PS_Run_Mode_Ok
    jmp     PS_Run_Done
PS_Run_Bad_Image:
    or      PSResult[4], PS_ST_IMAGE_INVALID
    jmp     PS_Run_Done

PS_Run_Mode_Ok:
    mov     eax, PSConfig
    test    eax, 80000000h
    jz      PS_Run_Bad_Address
    test    eax, 7f0000ffh
    jnz     PS_Run_Bad_Address

    call    PS_Pci_Read
    mov     PSResult[8], eax
    cmp     ax, PS_VENDOR_ATI
    jne     PS_Run_Bad_Base
    or      PSResult[4], PS_ST_ATI
    shr     eax, 16
    cmp     ax, PS_DEVICE_CEZANNE
    je      short PS_Run_Bars
    or      PSResult[4], PS_ST_NOT_CEZANNE
    jmp     PS_Run_Done

PS_Run_Bars:
    ; BAR0: 64-bit memory, high half zero.
    mov     eax, PSConfig
    or      eax, PS_CFG_BAR0
    call    PS_Pci_Read
    mov     PSResult[12], eax
    test    eax, PS_BAR_IO
    jnz     PS_Run_Bad_Base
    and     eax, PS_BAR_TYPE_MASK
    cmp     eax, PS_BAR_TYPE_64
    jne     PS_Run_Bad_Base
    mov     eax, PSConfig
    or      eax, PS_CFG_BAR0_HIGH
    call    PS_Pci_Read
    mov     PSResult[16], eax
    test    eax, eax
    jnz     PS_Run_Bad_Base
    ; BAR5: 32-bit memory.
    mov     eax, PSConfig
    or      eax, PS_CFG_BAR5
    call    PS_Pci_Read
    mov     PSResult[20], eax
    test    eax, PS_BAR_IO OR PS_BAR_TYPE_MASK
    jnz     PS_Run_Bad_Base
    and     eax, NOT 0fh
    jz      PS_Run_Bad_Base
    mov     ebx, eax

    ; The BAR5 pages.
    mov     ecx, PS_PAGE_BYTES
    lea     eax, [ebx+PS_MP0_PAGE]
    call    PS_Map
    jc      PS_Run_Done
    mov     PSMp0, eax
    lea     eax, [ebx+PS_MM_PAGE]
    call    PS_Map
    jc      PS_Run_Done
    mov     PSMm, eax
    lea     eax, [ebx+PS_HDP_PAGE]
    call    PS_Map
    jc      PS_Run_Done
    mov     PSHdp, eax
    lea     eax, [ebx+PS_SDMA_PAGE]
    mov     ecx, PS_SDMA_BYTES
    call    PS_Map
    jc      PS_Run_Done
    mov     PSSdma, eax
    mov     eax, ebx
    mov     ecx, PS_MMIO_BYTES
    call    PS_Map
    jc      PS_Run_Done
    mov     PSMmio, eax
    ; The carve-out buffers and the image staging.
    mov     ebx, PSResult[12]
    and     ebx, NOT 0fh
    lea     eax, [ebx+PS_BUF_OFFSET]
    mov     ecx, PS_BUF_BYTES
    call    PS_Map
    jc      PS_Run_Done
    mov     PSBuf, eax
    lea     eax, [ebx+PS_FW_OFFSET]
    mov     ecx, PS_FW_MAX
    call    PS_Map
    jc      PS_Run_Done
    mov     PSFw, eax
    lea     eax, [ebx+PS_SD_OFFSET]
    mov     ecx, PS_SD_BYTES
    call    PS_Map
    jc      PS_Run_Done
    mov     PSSd, eax
    lea     eax, [ebx+PS_DATA_OFFSET]
    mov     ecx, PS_DATA_BYTES
    call    PS_Map
    jc      PS_Run_Done
    mov     PSData, eax
    lea     eax, [ebx+PS_CP_OFFSET]
    mov     ecx, PS_CP_BYTES
    call    PS_Map
    jc      PS_Run_Done
    mov     PSCp, eax
    or      PSResult[4], PS_ST_MAPPED

    ; The carve-out's GPU address: FB_LOCATION_BASE in 16 MiB units
    ; (mmhub_v1_0: base << 24); its system address: FB_OFFSET << 24
    ; (gfxhub_v1_0_get_mc_fb_offset).
    mov     edi, PSMm
    mov     eax, [edi+PS_MM_FB_LOCATION_BASE]
    mov     PSResult[28], eax
    test    eax, eax
    jz      PS_Run_Bad_Fb
    cmp     eax, 0ffffffffh
    je      PS_Run_Bad_Fb
    mov     edx, eax
    shr     edx, 8
    shl     eax, 24
    mov     PSSdGpuLo, eax
    mov     PSSdGpuHi, edx
    push    eax
    push    edx
    add     eax, PS_BUF_OFFSET
    adc     edx, 0
    mov     PSResult[32], eax
    mov     PSResult[36], edx
    pop     edx
    pop     eax
    add     eax, PS_TMR_OFFSET
    adc     edx, 0
    mov     PSResult[120], eax
    mov     PSResult[124], edx

    mov     eax, [edi+PS_MM_FB_OFFSET]
    mov     PSResult[116], eax
    test    eax, eax
    jz      PS_Run_Bad_Fb
    cmp     eax, 0ffffffffh
    je      PS_Run_Bad_Fb
    mov     edx, eax
    shr     edx, 8
    shl     eax, 24
    add     eax, PS_TMR_OFFSET
    adc     edx, 0
    mov     PSResult[128], eax
    mov     PSResult[132], edx

    ; SDMA0 before.
    mov     edi, PSSdma
    mov     eax, [edi+PS_SDMA0_UCODE_ADDR]
    mov     PSResult[168], eax
    mov     eax, [edi+PS_SDMA0_F32_CNTL]
    mov     PSResult[172], eax

    ; Mode 4: the SDMA0 test alone, no PSP traffic.
    cmp     PSMode, 4
    jne     short PS_Run_Cp
    call    PS_Sdma_Test
    jmp     PS_Run_Done

PS_Run_Cp:
    ; Mode 6: the gfx ring test alone, no PSP traffic.
    cmp     PSMode, 6
    jne     short PS_Run_Mailbox
    mov     edi, PS_R_GC_BEFORE
    call    PS_Gc_Read
    call    PS_Cp_Test
    mov     edi, PS_R_GC_AFTER
    call    PS_Gc_Read
    jmp     PS_Run_Done

PS_Run_Mailbox:
    cmp     PSMode, 5
    jne     short PS_Run_Mailbox_Read
    mov     edi, PS_R_GC_BEFORE
    call    PS_Gc_Read
PS_Run_Mailbox_Read:
    ; The mailbox before.
    mov     esi, PSMp0
    mov     eax, [esi+PS_MP0_C2PMSG_64]
    mov     PSResult[40], eax
    mov     eax, [esi+PS_MP0_C2PMSG_67]
    mov     PSResult[44], eax
    mov     eax, [esi+PS_MP0_C2PMSG_69]
    mov     PSResult[48], eax
    mov     eax, [esi+PS_MP0_C2PMSG_70]
    mov     PSResult[52], eax
    mov     eax, [esi+PS_MP0_C2PMSG_71]
    mov     PSResult[56], eax
    mov     eax, [esi+PS_MP0_C2PMSG_81]
    mov     PSResult[60], eax
    test    PSResult[40], PS_RESPONSE_FLAG
    jnz     short PS_Run_Ready
    or      PSResult[4], PS_ST_NOT_READY
    jmp     PS_Run_Done

PS_Run_Ready:
    ; Zero the ring, command and fence buffers.
    mov     edi, PSBuf
    mov     ecx, PS_BUF_BYTES / 4
    xor     eax, eax
    cld
    rep     stosd
    mov     PSFence, 0

    ; psp_v12_0_ring_create, KM ring.
    mov     eax, PSResult[32]
    mov     [esi+PS_MP0_C2PMSG_69], eax
    mov     eax, PSResult[36]
    mov     [esi+PS_MP0_C2PMSG_70], eax
    mov     dword ptr [esi+PS_MP0_C2PMSG_71], PS_RING_BYTES
    mov     dword ptr [esi+PS_MP0_C2PMSG_64], PS_CMD_INIT_GPCOM_RING
    call    PS_Settle
    call    PS_Wait_Response
    mov     PSResult[64], eax
    mov     PSResult[68], ecx
    jnc     short PS_Run_Created
    or      PSResult[4], PS_ST_CREATE_TIMEOUT
    jmp     short PS_Run_Destroy
PS_Run_Created:
    and     eax, PS_RESPONSE_MASK
    cmp     eax, PS_RESPONSE_FLAG
    je      short PS_Run_Create_Ok
    or      PSResult[4], PS_ST_CREATE_ERROR
    jmp     short PS_Run_Read_After_Create
PS_Run_Create_Ok:
    or      PSResult[4], PS_ST_CREATED
PS_Run_Read_After_Create:
    mov     eax, [esi+PS_MP0_C2PMSG_67]
    mov     PSResult[72], eax
    mov     eax, [esi+PS_MP0_C2PMSG_69]
    mov     PSResult[76], eax
    mov     eax, [esi+PS_MP0_C2PMSG_70]
    mov     PSResult[80], eax
    mov     eax, [esi+PS_MP0_C2PMSG_71]
    mov     PSResult[84], eax

    ; Modes 2 and 3: the commands, only through a ring the PSP took.
    cmp     PSMode, 1
    je      short PS_Run_Destroy
    test    PSResult[4], PS_ST_CREATED
    jz      short PS_Run_Destroy
    cmp     PSMode, 5
    jne     short PS_Run_Load_Sdma
    call    PS_Load_Gfx
    jmp     short PS_Run_Destroy
PS_Run_Load_Sdma:
    call    PS_Load_Sdma

PS_Run_Destroy:
    ; psp_v12_0_ring_stop: sent whatever the create answered, so a ring
    ; the PSP half-took is not left behind.
    mov     dword ptr [esi+PS_MP0_C2PMSG_64], PS_CMD_DESTROY_RINGS
    call    PS_Settle
    call    PS_Wait_Response
    mov     PSResult[88], eax
    mov     PSResult[92], ecx
    jnc     short PS_Run_Destroyed
    or      PSResult[4], PS_ST_DESTROY_TIMEOUT
    jmp     short PS_Run_After
PS_Run_Destroyed:
    or      PSResult[4], PS_ST_DESTROYED
PS_Run_After:
    mov     eax, [esi+PS_MP0_C2PMSG_67]
    mov     PSResult[96], eax
    mov     eax, [esi+PS_MP0_C2PMSG_81]
    mov     PSResult[100], eax
    mov     edi, PSBuf
    mov     eax, [edi]
    mov     PSResult[104], eax
    mov     eax, [edi+PS_FENCE_AT]
    mov     PSResult[108], eax

    cmp     PSMode, 5
    jne     short PS_Run_Mode_3
    mov     edi, PS_R_GC_AFTER
    call    PS_Gc_Read
    jmp     short PS_Run_Done

PS_Run_Mode_3:
    ; Mode 3: run SDMA0 on the image the PSP just accepted.
    cmp     PSMode, 3
    jne     short PS_Run_Done
    test    PSResult[4], PS_ST_LOAD_OK
    jz      short PS_Run_Done
    call    PS_Sdma_Test
    jmp     short PS_Run_Done

PS_Run_Bad_Fb:
    or      PSResult[4], PS_ST_FB_INVALID
    jmp     short PS_Run_Done
PS_Run_Bad_Address:
    or      PSResult[4], PS_ST_ADDRESS_INVALID
    jmp     short PS_Run_Done
PS_Run_Bad_Base:
    or      PSResult[4], PS_ST_BASE_INVALID
PS_Run_Done:
    popad
    ret
EndProc PS_Run

BeginProc PS_Reset_Result
    pushad
    mov     edi, OFFSET32 PSResult + 4
    mov     ecx, PS_RESULT_DWORDS - 1
    xor     eax, eax
    cld
    rep     stosd
    mov     PSMp0, eax
    mov     PSMm, eax
    mov     PSHdp, eax
    mov     PSSdma, eax
    mov     PSBuf, eax
    mov     PSFw, eax
    mov     PSFence, eax
    mov     PSSd, eax
    mov     PSData, eax
    mov     PSSdGpuLo, eax
    mov     PSSdGpuHi, eax
    mov     PSMmio, eax
    mov     PSCp, eax
    popad
    ret
EndProc PS_Reset_Result

BeginProc PS_W32_DeviceIoControl
    cmp     ecx, DIOC_OPEN
    je      PS_Dioc_Ok
    cmp     ecx, DIOC_CLOSEHANDLE
    je      PS_Dioc_Ok
    cmp     ecx, PS_DIOC_RUN
    jne     PS_Dioc_Fail

    pushad
    mov     ebx, esi
    mov     ebp, [ebx.lpvInBuffer]
    test    ebp, ebp
    jz      PS_Dioc_Copy_Fail
    mov     ecx, [ebx.cbInBuffer]
    cmp     ecx, PS_IN_MIN_BYTES
    jb      PS_Dioc_Copy_Fail
    mov     edi, [ebx.lpvOutBuffer]
    test    edi, edi
    jz      PS_Dioc_Copy_Fail
    cmp     [ebx.cbOutBuffer], PS_RESULT_DWORDS * 4
    jb      PS_Dioc_Copy_Fail

    call    PS_Reset_Result
    mov     eax, [ebp+PS_IN_CONFIG]
    mov     PSConfig, eax
    mov     eax, [ebp+PS_IN_MODE]
    mov     edx, eax
    shr     edx, 8
    mov     PSCpFlags, edx
    and     eax, 0ffh
    mov     PSMode, eax
    ; The image must lie inside the caller's buffer.
    mov     eax, [ebp+PS_IN_FW_BYTES]
    sub     ecx, PS_IN_FW
    cmp     eax, ecx
    jbe     short PS_Dioc_Image_Fits
    xor     eax, eax
PS_Dioc_Image_Fits:
    mov     PSFwBytes, eax
    lea     eax, [ebp+PS_IN_FW]
    mov     PSFwSource, eax
    call    PS_Run

    mov     edi, [ebx.lpvOutBuffer]
    mov     esi, OFFSET32 PSResult
    mov     ecx, PS_RESULT_DWORDS
    cld
    rep     movsd
    mov     eax, [ebx.lpcbBytesReturned]
    test    eax, eax
    jz      short PS_Dioc_Copy_Done
    mov     dword ptr [eax], PS_RESULT_DWORDS * 4
PS_Dioc_Copy_Done:
    popad
PS_Dioc_Ok:
    xor     eax, eax
    ret

PS_Dioc_Copy_Fail:
    popad
PS_Dioc_Fail:
    mov     eax, 1
    ret
EndProc PS_W32_DeviceIoControl

BeginProc PS_Dynamic_Init
    clc
    ret
EndProc PS_Dynamic_Init

BeginProc PS_Dynamic_Exit
    clc
    ret
EndProc PS_Dynamic_Exit

Begin_Control_Dispatch PS
    Control_Dispatch Sys_Dynamic_Device_Init, PS_Dynamic_Init
    Control_Dispatch Sys_Dynamic_Device_Exit, PS_Dynamic_Exit
    Control_Dispatch W32_DeviceIoControl, PS_W32_DeviceIoControl
End_Control_Dispatch PS

VxD_LOCKED_CODE_ENDS

end
