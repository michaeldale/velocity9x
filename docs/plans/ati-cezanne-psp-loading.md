# Loading the Cezanne's engine microcode through the PSP

Date: 2026-12-06. Status: Phases 0, 1 and 2 done, Phase 4's loading
done; its CP start stalled the same day and ran its first ring on
2026-12-07 (boot 88, MEC unhalted), on
M-VEYK4N ([record](../decisions/2026-12-06-cezanne-psp-ring.md)): no
ring at boot; the PSP takes a GPCOM ring from Windows 98 without the IH
reroute and releases it; SETUP_TMR and LOAD_IP_FW SDMA0 then complete
with status 0 (Phase 2, first half). Phase 2 passed at boot 62 the same
day: SDMA0 ran a write, a 4 KiB fill, a 4 KiB copy and a fence
byte-exact, but only after the SMU message PowerUpSdma (0Eh on the
driver mailbox, C2PMSG_66/82/90), which Linux sends in sdma_v4_0_hw_init
on an APU; without it the engine never read its ring. Michael chose this
path over staying at tier 0, 2026-12-06.

Parent: [ati-renoir-cezanne-gfx9.md](ati-renoir-cezanne-gfx9.md), whose
Phase 3 (SDMA0 microcode through its own port, Carrizo's way) is blocked:
on M-VEYK4N every microcode ADDR port reads FFFFFFFFh and SDMA0's ignores
writes, while the PSP's secure OS looks alive
([register probe](../decisions/2026-12-06-cezanne-register-probe.md)).
This plan replaces that phase. Its end state is the parent's Phase 3 gate:
SDMA0 running AMD's microcode, a constant fill and a copy byte-exact.
Phases 4-6 of the parent (DirectDraw on SDMA, flips, CP and 3D) then
follow, with every engine's microcode going through the path built here.

Every fact about the PSP below is from Linux v6.12 source
(`psp_v12_0.c`, `amdgpu_psp.c`, `amdgpu_psp.h`, `psp_gfx_if.h`) and is
unmeasured unless a record is cited.

## How Linux does it on Renoir/Cezanne (PSP 12.0.1)

- **Boot loader steps skipped.** `psp_v12_0_bootloader_load_sysdrv/sos`
  return at once when MP0 C2PMSG_81 (the secure OS "sign of life") is
  non-zero: on an APU the system BIOS has already started the PSP's
  secure OS. On M-VEYK4N C2PMSG_81 reads non-zero and counts (boot 58).
  So nothing is loaded into the PSP itself; no sys driver, no sOS binary.
- **No autoload, no boot-time TMR.** `psp_early_init` sets
  `autoload_supported = false` and `boot_time_tmr = false` for 12.0.1, so
  the driver allocates the Trusted Memory Region and loads each engine's
  firmware with its own command.
- **The kernel-mode (GPCOM) ring.** `psp_v12_0_ring_create`: first
  `psp_v12_0_reroute_ih` (two GFX_CTRL_CMD_ID_GBR_IH_SET (80000h)
  commands through C2PMSG_69/70/64, routing VMC and UMC interrupts to IH
  ring 1), then C2PMSG_69 = ring MC address low, C2PMSG_70 = high,
  C2PMSG_71 = ring size (1000h), C2PMSG_64 = ring type << 16 (KM = 2, so
  GFX_CTRL_CMD_ID_INIT_GPCOM_RING 20000h), wait 20 ms, then poll
  C2PMSG_64 for bit 31 with the status (bits 15:0) zero. C2PMSG_64 read
  80000000h on M-VEYK4N before anything was sent: ready, no error.
- **A command.** A 1024-byte `psp_gfx_cmd_resp` in a 4 KiB-aligned
  command buffer (buf_size, buf_version, cmd_id at +8, the command's
  fields from +28, the response at +864: status, fw_addr, tmr_size). One
  64-byte `psp_gfx_rb_frame` per command in the ring: command buffer MC
  address, fence MC address, fence value. The write pointer, in dwords,
  goes to C2PMSG_67 (MP0, BAR5 5820Ch); completion is the fence value
  appearing in the fence buffer, then the response status read.
- **TMR.** GFX_CMD_ID_SETUP_TMR (5) with a 4 MiB region
  (`PSP_TMR_SIZE`), 1 MiB aligned (`PSP_TMR_ALIGNMENT`), in VRAM (the
  carve-out on an APU): its MC address, its size, `virt_phy_addr` = 1 and
  its system physical address (`amdgpu_gmc_vram_pa`: the carve-out's
  system base plus the offset). Stays the PSP's until DESTROY_TMR.
- **Each engine.** GFX_CMD_ID_LOAD_IP_FW (6): the MC address of a 4 KiB-
  aligned copy of the firmware payload (the image after its header), its
  size, and a type: SDMA0 9, CP_CE 3, CP_PFP 2, CP_ME 1, CP_MEC 4, the
  MEC jump table CP_MEC_ME1 5, RLC_G 8, and the RLC restore lists 20-22
  where the RLC image carries them. The PSP copies it into the TMR and
  writes the engine's instruction memory; the engine is then started as
  if its microcode had been loaded directly (sdma_v4_0 and gfx_v9_0 skip
  their own port writes when the load type is PSP).
- **Order** (`psp_load_fw`): ring, TMR, every IP firmware, then the ASD
  and trusted applications. The ASD and TAs (HDCP, DTM, RAS, secure
  display) are not needed to run the engines; this plan leaves them out.
- **Firmware names.** 1002:1638 is "green_sardine" to Linux
  (`amdgpu_device.c`: every CHIP_RENOIR id but 1636h and 164Ch), so the
  files are `green_sardine_sdma.bin`, `_ce`, `_pfp`, `_me`, `_mec`,
  `_mec2`, `_rlc` from linux-firmware, not the `renoir_*` names the
  parent plan assumed. Licence: `LICENSE.amdgpu`, as Carrizo's; the WHENCE
  entry is read before any file enters the tree.

## Memory

The PSP takes GPU (MC) addresses; context 0 is off and the system
aperture covers the carve-out, so an MC address is F4_0000_0000 plus the
carve-out offset (512 MiB carve-out, measured). The CPU writes the same
bytes through BAR0 (E0000000h, the first 256 MiB of the carve-out). The
PSP's system physical address for the TMR is 7_F000_0000 plus the
offset (FB_OFFSET 7F0h, measured; to confirm against Linux's
`amdgpu_gmc_vram_pa` before use).

Proposed layout, all inside BAR0's window and outside the 16 MiB the
family maps for the desktop and the DirectDraw heap, and below the
4 MiB engine window the mini-VDD maps for the VI rows at BAR0 + 240 MiB
(`src\minivdd32\loader.asm`), which the parent's later phases will want
(offsets from the carve-out base):

| What | Offset | Size |
| --- | --- | --- |
| TMR | 64 MiB | 4 MiB (1 MiB aligned) |
| PSP ring | 72 MiB | 4 KiB |
| Command buffer | 72 MiB + 4 KiB | 4 KiB |
| Fence buffer | 72 MiB + 8 KiB | 4 KiB |
| Firmware staging (one image at a time) | 73 MiB | 1 MiB |

The TMR belongs to the PSP from SETUP_TMR on: nothing in Windows 98 may
ever write it. While the family maps only 16 MiB this holds by
construction; any later heap growth has to reserve it.

## Phases

0. **Read-only, before any write.** Extend V9XRNAU with C2PMSG_67 (the
   ring write pointer), C2PMSG_69-71 already read, and the SMU's GFXOFF
   state; read twice across a minute to see which PSP registers move.
   Fetch the green_sardine images and record their header fields
   (`common_firmware_header`: ucode size, array offset, version) with a
   host test, as Carrizo's microcode has. Gate: host tests, check-tree.
1. **The ring.** A write probe `V9XRNPS.EXE` + `RNPS.VXD` (the RNAE
   pattern: a whitelist of exactly C2PMSG_64/67/69/70/71 in BAR5, plus the
   BAR0 window for the ring, command and fence buffers). Steps: zero the
   three buffers through BAR0; INIT_GPCOM_RING without the IH reroute
   (Windows 98 has no IH ring; if the PSP refuses, a second run adds the
   reroute as Linux does); poll C2PMSG_64; then one harmless command to
   prove the round trip: GFX_CMD_ID_SETUP_TMR is the first real one, so
   the probe stops after the ring create and a DESTROY_RINGS (30000h),
   leaving the PSP as found. Gate: C2PMSG_64 bit 31 with status 0 after
   create and after destroy, the machine still answering. Owner warned:
   a PSP fault can hang the SoC until power-off.
2. **TMR and SDMA0.** Same tool, more steps: ring create, SETUP_TMR (4
   MiB at 64 MiB), fence and response checked; LOAD_IP_FW SDMA0 from
   `green_sardine_sdma.bin`; then, as Carrizo's SDMA write probe did and
   with sdma_v4_0's register sequence (SDMA0_BASE segment 1260h): ring
   buffer in the carve-out, unhalt (SDMA0_F32_CNTL), one constant fill and
   one copy, compared byte-exact through BAR0. The TMR and the loaded
   microcode stay until the next restart, which matches a driver that does
   this once per boot. Gate: the fill and copy byte-exact; SDMA0_VERSION
   or the microcode's own version register showing the loaded image.
   **Passed, boot 62**, with one step the plan missed: SMU PowerUpSdma
   (driver mailbox) before the start sequence. Order that worked: ring,
   SETUP_TMR, LOAD_IP_FW SDMA0 (engine still gated), PowerUpSdma, golden
   settings, gfx ring, unhalt. The version-register half of the gate was
   not checked; the byte-exact run stands in for it.
3. **Where it lives in the driver.** The firmware images (about 400 KiB
   for SDMA, CP and RLC together) do not fit the 16-bit driver; Carrizo's
   sit in the 32-bit HAL. Options: the HAL at DirectDraw init (as
   Carrizo's SDMA load), or the mini-VDD at boot (ring 0, one place,
   survives a DirectDraw-less session). Decided after Phase 2 with the
   measured cost; a design change either way, for Michael. Proposed
   2026-12-07: the HAL, in
   [ati-cezanne-engine-integration.md](ati-cezanne-engine-integration.md).
4. **The rest of the engines** (with the parent's Phase 6): CE, PFP, ME,
   MEC and its jump table, RLC_G and its restore lists, in Linux's order,
   then gfx_v9_0's start sequence. **Loading passed, boots 63 and 64**
   (`V9XRNPS gfx`, all ten status 0, on warm restarts; the PSP starts
   the RLC itself). **The CP stalls** (`V9XRNPS cp`): unhalted, it
   fetches 98h dwords and stops before its first packet, PFP/CE/RCIU
   busy, whatever the ring holds; boot 65's stall registers name it:
   PFP_RCIU_READ_PENDING, a register read of the PFP's own that never
   returns. Golden settings, constants_init and an RLC restart (boot 66)
   change nothing. CSIB and the full clear-state ring (boot 69) change
   nothing either; GRBM_GFX_INDEX was found at 0, not broadcast, and
   with broadcast set (boot 70) the RCIU read wait goes, but the PFP
   still runs no packet. The stall registers then read as a ring fetch
   that never returns. **The CP ran at boot 88 (2026-12-07)**:
   SCRATCH_REG0 DEADBEEFh and the whole 1024-dword ring consumed, once
   the MEC was unhalted (`cp bcast hub golden consts csb rlc mec`).
   GFXHUB's setup alone (boot 86) changed nothing; the PFP does not
   fetch while the MEC is halted. Which other steps are needed is
   untested. Michael left Phase 3's placement open
   ("whichever", 2026-12-06).

## Unknowns that need a measurement

- Whether the PSP accepts a ring from a driver that did not reroute its
  interrupts (Linux always does), and whether a ring left by UEFI GOP or
  by a previous Windows 98 boot is already there (C2PMSG_64/67 before
  the create).
- Whether SETUP_TMR succeeds a second time after a warm restart without
  a DESTROY_TMR (Linux destroys it at shutdown; Windows 98 will not).
  If not, the driver must tell a fresh boot from a warm one.
- Whether the PSP checks that the TMR's system physical address lies in
  the carve-out it knows, and which value of FB_OFFSET's units is right.
- Whether green_sardine images load on this PSP firmware (SMU 64.63.0,
  sOS version unread).

## Risks

- **The PSP is a security processor.** A bad command may be refused
  harmlessly, or may wedge it until a cold boot. Every write probe runs
  with the owner present and warned, one step at a time.
- **One remote machine**, as for the parent plan.
- **Size.** If the ring needs the IH reroute or a warm-restart path, the
  work grows; the plan stops and reports before building around it.

## Decisions for Michael

1. Phase 3 placement: the HAL or the mini-VDD.
2. Whether to bring the ASD and trusted applications in at all (not
   needed for the engines; HDCP and secure display have no use on
   Windows 98).
