# AMD Renoir/Cezanne (Vega iGPU, GFX9 + DCN 2.1) in the ati family

Date: 2026-12-02

Status: Phase 1 coded and installed on M-VEYK4N 2026-12-06 (branch
`cezanne-native`, boot 57: the driver reports the Cezanne row, the owner
sees a normal desktop); DP audio understood and hooked the same day
([AFMT memory power](../decisions/2026-12-06-cezanne-dp-audio-afmt-memory-power.md)).
Michael plans native support (2D, then
3D) on the GitHub 27 reporter's machine. What
we already know about the chip comes from the display-audio work of
2026-12-02 ([left off](../decisions/2026-12-02-cezanne-dp-audio-left-off.md),
[enabled](../decisions/2026-12-02-cezanne-dp-audio-enabled.md)); every
engine fact below is from Linux `amdgpu` source and unmeasured unless a
record is cited.

Target: the GPU in the Ryzen 9 5900HX, PCI `1002:1638` rev C4
("Cezanne", which Linux binds as `CHIP_RENOIR | AMD_IS_APU`). A seventh
chip generation in the one `ati` family (a vendor's chips are never
split across families), in its
own module tree `src/chipsets/ati/soc15/` (Linux files GFX9 and later
under `soc15.c`, after the register layout they share). Test machine:
`M-VEYK4N` (EinVersuchIstEsWert's mini PC, GitHub 27 and 38), Windows 98
SE booted through ReBIOS with no CSM, on `vbe` at 1024x768x16, DP into an
AORUS FO48U. Reached only over the relay; the owner listens and looks,
there is no capture.

Templates: [Carrizo](ati-carrizo-gfx8.md) and
[Carrizo 3D](ati-carrizo-gfx8-3d.md) are the nearest finished bring-up
(an APU, a carve-out, microcode for every engine, SDMA first, then the CP).
What changes on Cezanne is the subject of this plan.

## Already measured on M-VEYK4N (2026-12-02)

- Display function `04:00.0`, register BAR5 at `F0600000`; HD Audio
  `1002:1637` at `04:00.1`.
- The DCN 2.1 register map matches Linux `dcn_2_1_0_offset.h` +
  `renoir_ip_offset.h` (byte offset = (IP segment base + index) x 4):
  `V9XRNAU` read 211 display registers that made sense against Linux's.
- ReBIOS's VBE mode leaves DIG3 driving DP SST, four lanes, video live.
- The SMU answers the VBIOS mailbox (`C2PMSG_67/83/91` at
  `58A0Ch/58A4Ch/58A6Ch`): `GetSmuVersion` = `00403F00h`, and it acked
  `UpdatePmeRestore` (`V9XRNSM`).
- Relay calls take ~20 s; remote help being on is the owner's consent
  to install, reboot and test.

## What differs from Carrizo, per Linux

| | Renoir/Cezanne per Linux | Consequence |
|---|---|---|
| Register layout | SoC15: each IP block (GC, SDMA, MMHUB, DCN, MP0/1, NBIO...) has segment bases in `renoir_ip_offset.h`; headers give dword indices per segment | One address helper (`soc15_reg(ip, seg, idx)`) in the new tree, host-tested against the header values already used by `V9XRNAU` |
| Microcode loading | Linux loads Renoir's firmware through the PSP by default; `amdgpu_ucode_get_load_type` still returns direct loading for `fw_load_type=0` on this generation (to re-read before relying on it). `gfx_v9_0.c` and `sdma_v4_0.c` keep direct-load code paths | Direct port loading is the first thing to try, as on Carrizo. If the PSP has locked the ports, the PSP path (`psp_v12_0.c`, a TMR and ring in memory) is a large extra phase |
| GFX power | Renoir's GFX block can be off (GFXOFF) or power-gated as firmware left it; Linux asks the SMU (`renoir_ppt.c`, `smu_v12_0.c`) to power it up and disallow GFXOFF | Read GC status first. The SMU mailbox already works, so an SMU message is a small step if needed |
| SDMA | One engine (`sdma_v4_0`), not two; its ring and ucode registers in the SDMA0 segment | 2D on SDMA0, as on Carrizo; new packet field layouts are minor (to check against `sdma_v4_0.c`/`vega10_sdma_pkt_open.h`) |
| Memory | Carve-out of system RAM set by the BIOS's UMA size; `gmc_v9_0.c`, `gfxhub_v1_0.c`/`mmhub_v1_0.c` set VMID 0's system aperture and FB location | VMID 0 with the system aperture over the carve-out and no GART, as on Carrizo, if the hubs allow it. GFXHUB and MMHUB are separate on GFX9: both need the same view |
| CP | `gfx_v9_0.c`: PFP, ME, CE, RLC (plus MEC, not needed). Ring `CP_RB0_*`, clear state from `clearstate_gfx9.h` | Same shape as Carrizo's CP phase, new register offsets and clear-state table |
| Tiling | GFX9 swizzle modes (`GB_ADDR_CONFIG`, `SW_*` per surface), no `GB_TILE_MODE` tables | Linear first, as every engine started; a swizzled depth buffer later if needed |
| Shader ISA | GFX9 ("Vega") ISA: GCN 3 encodings with additions and some changed opcodes | `vi_shader.c`'s encoder is the starting point; every opcode used gets checked against the Vega ISA document, host-tested |
| Display | DCN 2.1: HUBP/DPP/MPC/OPP/OTG pipes, not DCE controllers. Flips write `HUBPREQ0_DCSURF_PRIMARY_SURFACE_ADDRESS(_HIGH)` with a flip-pending/update-lock dance (`dcn20_hubp.c`, `hubp2_program_surface_flip_and_addr`); vblank from the OTG | A new scanout module; nothing in `eg_scanout.c` carries over. Mode setting stays VBE (ReBIOS) |
| Display audio | DCN 2.1 audio enable is mapped (`V9XRNAE`) but only gives hum | Goes in this family's `post_mode_set` per [display-audio-hdmi-dp.md](display-audio-hdmi-dp.md) Phase 6, once it gives music |

## Phases

0. **Baseline (partly done).** `vbe` runs; record GDI and mode-cycle
   results on the current build when the machine is back. The VBE mode
   list is read (the vbe package's V9XMODES.INI, boot 55, 2026-12-06):
   VBE 3.0, 48 MiB, no 8 bpp mode, 16 and 32 bpp from 640x480 to
   2560x1440; the FO48U's EDID prefers 3840x2160, which ReBIOS does not
   list.
1. **Identity.** Claim `1002:1638` exactly in the `ati` manifest as a
   tier-0 chip with no hooks (`soc15/cezanne_hw16.c`), so the INF names
   it and the driver reads BAR5. Renoir `1002:1636` and other Cezanne
   ids only when a machine with one reports in. Gate: host tests,
   `run-checks.ps1`, then an install on M-VEYK4N with no change in
   behaviour from `vbe`. Coded 2026-12-06 with the vbe package's
   behaviour on this machine (screen shadow on, no write-combining yet);
   the tree name is the plan's `soc15/` (decision 1 below still open).
   Host tests, check-tree and run-checks pass. Installed by WININIT
   rename over the vbe devnode (boot 57): all six files hash-match,
   V9XHW.INI `Adapter=AMD Radeon Vega (Cezanne)`, desktop normal per the
   owner. Device Manager still shows the vbe INF's name until the ati
   package is installed properly. GDI and mode-cycle runs not done.
   **Gate not met at 800x600x16:** a live switch there (boot 58) gave a
   "totally glitched" screen, where the owner says the vbe package's
   800x600 worked. ReBIOS gives that mode a 1664-byte pitch, the only
   16 bpp baseline row whose pitch is not width x 2; 1024x768x16 (pitch
   2048) is fine. Measured (boot 58, V9XRNAU now reads HUBP0-3 and
   OTG0-3; [1024](../probe/2026-12-02-cezanne-audio-m-veyk4n/V9XRNAU-b58-scanout-1024.INI),
   [800](../probe/2026-12-02-cezanne-audio-m-veyk4n/V9XRNAU-b58-scanout-800.INI)):
   at 800x600 HUBP0 scans an 800x600 RGB565 viewport at pitch 340h = 832
   pixels = 1664 bytes from offset 0, and the driver draws at 1664
   (V9XBOOT.INI Surface); GDI's own view (screenshot) is clean. So the
   stride the driver uses and the one the hardware scans agree, and the
   shadow copies with that one pitch. OTG0's totals are A6Dh x 5BEh in
   both modes: ReBIOS keeps one output timing and scales each mode to it,
   so a scaler fault in ReBIOS's 800x600 would show under any driver. The
   owner's later remarks ("So I am blind there", "it was not selectable")
   leave open whether vbe's 800x600 was ever seen working. The owner's
   description (03:12 UTC): horizontal stripes, repeating and shifted
   sideways, the picture stretched at 800x600 and not at 1024x768. That
   points at ReBIOS's scaling of 800x600 to its fixed output timing, not
   at the driver's stride. Not fixed.
2. **Done 2026-12-06** through `V9XRNAU` widened to 512 KiB, not a new
   tool ([record](../decisions/2026-12-06-cezanne-register-probe.md)):
   512 MiB carve-out at GPU F4_0000_0000 (system 7_F000_0000), GFX on,
   every engine halted, every microcode ADDR port reads FFFFFFFFh, the
   PSP apparently running. The one-register write test then ran (boot
   59): SDMA0_UCODE_ADDR read FFFFFFFFh before and after writes of 0, 10h
   and 0. **Phase 3 as written is blocked: direct loading is not
   available. Decision 2 taken (Michael, 2026-12-06): the PSP path,
   planned in [ati-cezanne-psp-loading.md](ati-cezanne-psp-loading.md),
   which replaces Phase 3. Firmware names are green_sardine_*, not
   renoir_* (Linux's 1638h mapping).** As planned: **Read-only register probe** (`RNMM.VXD` + `V9XRNMM.EXE`, the
   `V9XRNAU` pattern): the BARs and their sizes; `MC_VM_FB_LOCATION_*`,
   `MC_VM_FB_OFFSET`, the system aperture and AGP registers in both
   GFXHUB and MMHUB; `GRBM_STATUS*`, `SRBM`/`GRBM_SOFT_RESET`; CP, RLC
   and SDMA0 halt and ucode state; the GFX power state; the PSP's
   status registers (`MP0` `C2PMSG_*` the bootloader uses) to see what
   it has loaded; HUBP0-3 surface addresses and pitch against the VBE
   LFB. Questions: is any microcode loaded; is GFX on; where is the
   carve-out and how big; does BAR0 map all of it; did the PSP lock the
   direct ucode ports.
3. **Microcode, direct, on SDMA0.** A write probe loads SDMA0's microcode
   through `SDMA0_UCODE_ADDR/DATA`, unhalts it, and runs a constant
   fill and a copy from a ring in the carve-out, byte-exact (Carrizo's
   probe with new offsets). Microcode: `renoir_sdma.bin` from
   linux-firmware (Cezanne uses Renoir's names; to confirm in
   `amdgpu_discovery`/`sdma_v4_0.c`), licence as Carrizo's. If the port
   does not take, stop and write the PSP sub-plan before anything else.
4. **DirectDraw on SDMA**: packet builders host-tested first, under the
   engine type Carrizo's SDMA uses if the packets match, a new one if not.
   The packets differ (SDMA 4 counts minus one), so it is a new type,
   ATI_SOC15. Built 2026-12-07 as Phase 3 of
   [ati-cezanne-engine-integration.md](ati-cezanne-engine-integration.md);
   not yet run.
5. **Flips and vblank** on DCN 2.1's HUBP0 (or whichever HUBP the probe
   finds scanning out), taken at the OTG's blank; a new `dcn21_scanout.c`.
   **Built 2026-12-07, not yet run.** Boot 58 found HUBP0 the only
   unblanked pipe and OTG0 the only running timing generator, with
   HUBP0's address low half 0, the carve-out's start as an MC address.
   - `soc15/dcn21_scanout.c` (pure, host-tested) does the address
     arithmetic, the "does HUBP0 scan the heap" check, and the
     pending test.
   - `engines/soc15_scanout.c` does the writes, following Linux's
     hubp2_program_surface_flip_and_addr: FLIP_TYPE cleared, the high
     half, then the low half. Pending is hubp2_is_flip_pending's test.
     The vertical blank comes from OTG0_STATUS.
   - The hook claims FLIP.
   - Flips are declined unless HUBP0 holds an address inside the heap
     as the HAL computes it. Its high half was never read, so the
     first boot shows whether the MC-address model is right; if it is
     wrong, flips fall back rather than land elsewhere.
   - The scanout lives in `engines\soc15_scanout.c`, not the name above:
     `dcn21_scanout.c` is the pure module, and two objects of one name
     cannot link into the HAL.
6. **CP and 3D**, in its own plan when Phase 5 is done: RLC + PFP/ME/CE,
   ring test, clear state, `gfx_v9_0_gpu_init` and golden registers, a
   solid rectangle with GFX9 shaders, then the Carrizo 3D sequence
   (Gouraud, depth, texture, HAL, V9XD32, games). OpenGL and Glide ride
   the same engine as on the other GCN chips.
7. **Display audio** (DP, this monitor): the hook from
   [display-audio-hdmi-dp.md](display-audio-hdmi-dp.md) Phase 6. The hum
   is understood (2026-12-06): `DIO_MEM_PWR_CTRL = 0` first, as Linux's
   DCN init does, then Linux's DP enable; the owner heard clean sound
   ([record](../decisions/2026-12-06-cezanne-dp-audio-afmt-memory-power.md)).
   Needs only BAR5 and the mode set, not the engines, so it can come
   straight after Phase 1. Coded 2026-12-06: `soc15/dcn21_audio.c` (the
   list, host-tested against the boot-57 run) and `cezanne_audio16.c`
   (BAR5 mapped through DPMI by `V9xDcnAudioMap`, applied after every
   mode set, outcome in V9XHW.INI `DisplayAudio=`).

## Unknowns that need a measurement

- Whether the PSP leaves the CP/SDMA/RLC ucode ports writable after
  ReBIOS's boot, or loads anything itself (the whole 2D/3D path turns on
  this).
- Whether GFX is powered and stays powered with no driver telling the
  SMU; if not, which SMU message holds it on.
- The carve-out size, whether BAR0 (possibly resizable) covers it, and
  whether Windows 98 can map it all (address space below 4 GiB on a
  16+ GiB machine).
- Whether ReBIOS's VBE mode sets reset or disturb any engine state, and
  whether a DOS box return re-runs one.
- Which HUBP/OTG pair drives DIG3, and whether a flip needs DCN's
  `HUBP_DCSURF_FLIP_CONTROL` immediate/vsync bit or the OTG update lock.

## Risks

- **PSP-only loading.** If the direct ports are locked, loading means
  speaking the PSP's ring protocol and a TMR: more work than all of
  Carrizo's 2D, and no other chip in the tree needs it.
- **One remote machine.** No capture: correctness is the owner's eyes
  plus `V9XGRAB` readbacks. Every write probe needs the owner's time, and
  a hang needs them to power-cycle.
- **APU address space.** A large carve-out may not fit Windows 98's
  linear space next to 16+ GiB of RAM; Phase 2 measures before any
  heap design.

## Decisions for Michael

1. Tree name `soc15/` (Linux's grouping) or `gfx9/`.
2. If Phase 3 finds the ports locked: write the PSP path, or keep the
   chip at tier 0 plus display hooks (flips, audio) only.
3. Microcode in the tree under LICENSE.amdgpu, as for Carrizo, once the
   Renoir files' WHENCE entry is read.
