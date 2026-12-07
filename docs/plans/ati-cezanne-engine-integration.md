# Cezanne engines in the driver: PSP load, SDMA 2D, then the CP

Date: 2026-12-07. Status: Michael approved the HAL placement and the
compiled-in microcode (2026-12-07). Phase 1 done the same day, host only.

Phase 3 of [ati-cezanne-psp-loading.md](ati-cezanne-psp-loading.md)
(where the loading lives) and Phase 4 of the parent
[ati-renoir-cezanne-gfx9.md](ati-renoir-cezanne-gfx9.md) (DirectDraw on
SDMA). Everything the driver will do has run from the probe `V9XRNPS` on
M-VEYK4N ([record](../decisions/2026-12-06-cezanne-psp-ring.md)):

- the GPCOM ring, SETUP_TMR and all ten LOAD_IP_FW at status 0, also on
  warm restarts with no DESTROY_TMR (boots 63, 64);
- SDMA0 fill, copy and fence byte-exact after SMU PowerUpSdma (boot 62);
- the CP's first ring at boot 88, after `nogfxoff` and with every probe
  switch on: GRBM broadcast, GFXHUB gart_enable, golden settings,
  constants_init, CSIB plus clear state, RLC restart, MEC unhalted.

The driver repeats those steps. It does not invent new ones.

## Placement: the HAL

The proposal is to put the loading in V9XHAL.DLL at engine validation,
next to Carrizo's SDMA start in `eng_vi.c`. The mini-VDD only maps.

- **Layering.** CLAUDE.md: hardware mechanics behind a backend, policy in
  host-testable C, "no policy in a VxD". The load is mostly policy: which
  image, in which order, what to do when a status is not 0. In a VxD that
  could not be unit-tested.
- **Size.** The six green_sardine images total about 517 KiB: SDMA
  17,408, CE 36,608, PFP 85,760, ME 69,376, MEC 268,224 and RLC 39,928
  bytes. They cannot go in the 16-bit driver. In a ring-0 VxD they would
  be locked memory for the whole session. The HAL (2.9 MB now) already
  carries Carrizo's images as generated C arrays (`vi_gfx_microcode.c`,
  `vi_sdma_microcode.c`).
- **Against it.** Without DirectDraw the engines are never loaded, and GDI
  stays on the CPU. That is today's state, so nothing is lost. Moving the
  load to the mini-VDD later would cost nothing in the policy code, which
  stays in `soc15/`.

The HAL loads once per boot, not once per mode. A flag in the shared
16-bit/HAL block records that the load was done. The block lives for the
whole Windows session, which a HAL static might not if the DLL is
unloaded. A mode switch only restarts the rings, as on Carrizo.

## Memory

The probe's buffers sit at carve-out 72-74 MiB. The driver moves them
into the 4 MiB window the mini-VDD already maps for VI chips at BAR0 +
240 MiB (`V9X_VI_RING_OFFSET`):

| What | Window offset | Size |
| --- | --- | --- |
| PSP ring, command buffer, fence | 0 | 12 KiB |
| GFXHUB context-0 page table (2 MiB of GART, 512 PTEs) | 16 KiB | 4 KiB |
| SDMA0 ring and its read-pointer and fence words | 64 KiB | 64 KiB |
| CP gfx ring and its writebacks | 128 KiB | 64 KiB |
| CSIB / clear-state buffer | 192 KiB | 64 KiB |
| Firmware staging, one image at a time | 1 MiB | 1 MiB |

The TMR stays at carve-out 64 MiB, 4 MiB. The CPU never maps it.

The PSP has not yet taken a ring or command buffer at this offset, so
the first driver run is also that measurement. If the PSP refuses, the
fallback is the measured 72 MiB, which needs a second window.

## Phases

0. **Measurements first** (probe only, one owner session, no driver
   change). Each answers a design question:
   - `V9XRNPS gfx` twice in one boot. Does a second SETUP_TMR or
     LOAD_IP_FW fail, succeed, or wedge the PSP? This decides how much
     the once-per-boot flag must be trusted.
   - `cp ... mec` (boot 88's run), then a mode switch, then the ring
     test only, no reload. Does a VBE mode set from ReBIOS disturb
     running engines? The same with a DOS box round trip.
   - The trim, in one series: boot 88's run without `hub`, without
     `golden consts`, without `csb rlc`. If a step is not needed, the
     driver still does it if Linux does. The trim only tells which
     failures to look for first.
   - Gate: the INIs saved and recorded in the decision record.

1. **Pure logic, host-tested**, in `src/chipsets/ati/soc15/`:
   - `psp12.c`: the command buffer and ring frame builders, the
     response checks, and the load order as a table.
   - `gfx9_fw.c`: header parsing and payload cutting, as
     `amdgpu_ucode_init_single_fw` does for PSP loading, including the
     RLC v2.1 restore lists. Tested against the recorded offsets and
     SHA-256s.
   - `gfxhub21.c`: the gart_enable register values from FB_OFFSET and
     the page-table address, tested against the values the probe wrote
     at boot 86 (in its INI).
   - SDMA 4.1 packets: a host test showing whether `vi_sdma.c`'s fill,
     copy and fence words equal the probe's byte-exact ones. A
     `sdma41.c` only if they differ.
   - The microcode generator extended to the green_sardine images, in
     the tree under LICENSE.amdgpu as Carrizo's are. WHENCE was read on
     2026-12-06: the same licence.
   - Gate: `build-host.ps1`, `check-tree.ps1`.

   **Done 2026-12-07**, with the names changed from those above:
   - `psp12.c` holds the payload cutting too; there is no `gfx9_fw.c`.
     `test_psp12.c` holds the ten cuts to boot 63's types and sizes and
     the record's offsets. It also checks that a header which lies is
     refused, and the TMR addresses and write pointer against boot 63.
   - `gfxhub9.c` (GC 9.3's hub is gfxhub_v1_0). `test_gfxhub9.c` applies
     its read-modify-writes to boot 86's before-values and gets its
     after-values, and gets the page-table base boot 86 read back.
   - `sdma41.c`: the packets differ. SDMA 4 writes every byte count
     minus one (Linux `sdma_v4_0_emit_fill_buffer`/`_copy_buffer`).
     So it builds SDMA 3's rows and lowers each count. `test_sdma41.c`
     matches the probe's boot-62 program word for word, except the fill
     header: the probe's had no fill size and a byte-uniform value.
     The builder keeps the dword fill size Carrizo measured. The first
     non-uniform fill in Phase 3 settles it.
   - `cezanne_microcode.c` from `scripts\gen-cezanne-microcode.ps1`:
     whole files, headers kept, SHA-256 checked. The PSP payloads are
     cut at run time, so the tested parser is what decides them. It is
     in the host build only; the HAL links it in Phase 3, when
     something uses it.

2. **Mini-VDD mapping.** Cezanne's BAR5 is 512 KiB: the PSP mailboxes
   (C2PMSG_64-81, 58200h-58244h) and the SMU driver mailbox (58A08h-58A68h) lie above
   `VI_MAP`'s 256 KiB. Either `V9XMINI_FN_VI_MAP` takes a size, or a
   `SOC15_MAP` service does the same with 512 KiB. That is a mapping
   only; the mini-VDD interprets nothing. `cezanne_hw16.c` then requests
   the map and the engine caps, as `carrizo_hw16.c` does, and still
   claims tier 0 if the HAL later declines.
   - Gate: `run-checks.ps1`. On M-VEYK4N, the desktop is unchanged
     (tier 0 behaviour), with V9XHW.INI showing the map.

   **Built 2026-12-07, run-checks passes, not yet run on M-VEYK4N.**
   - A new call, `V9XMINI_FN_SOC15_MAP` (0034h), not a size argument
     on `VI_MAP`, so Carrizo's, Mullins' and Oland's call is unchanged.
     It has VI_MAP's checks over a 512 KiB, 512 KiB-aligned BAR5. The
     identity read is NBIO's RCC_CONFIG_MEMSIZE at 378Ch (200h measured),
     not 5428h.
   - The 16-bit wrapper `V9xMiniSoc15Map` is a second entry into
     `V9xMiniViMap`'s body. A copy did not fit `_TEXT`.
   - The hook body and its diagnostics are in `cezanne_engine16.c`
     (LEAFCODE), as Oland's are. `cezanne_hw16.c` keeps two near
     thunks. With them in `_TEXT` the ati image was 753 bytes over
     its 57,344-byte budget. It is now 57,341 bytes, 3 bytes under. The
     next `_TEXT` addition in this family has to move something out.
   - The hook claims no engine (type NONE, no caps), so the HAL's
     selector sees what it saw before. V9XHW.INI gains CezanneEngine
     (`mapped-no-engine`, `map-refused` or `bars-refused`), CezanneBar0,
     CezanneBar5, CezanneMmio, CezanneWindow and CezanneWindowBytes. On a
     refusal, CezanneWindow holds the refused value and CezanneWindowBytes
     the mini-VDD's reason.
   - What changes on the machine: with a hook present, the descriptor is
     marked VALID with engine type NONE, rather than left all zero. dd16.c
     treats this as "a family with a hook but no engine". Whether another
     row already runs that way was not checked. The owed boot checks that
     the desktop and DxDiag behave as before.

3. **The load and SDMA 2D in the HAL** (`eng_soc15.c`, or an SDMA 4
   path in `eng_vi.c` if the packet test in Phase 1 matches). At engine
   validation, unless the flag is set:
   - SMU DisallowGfxOff, then PowerUpSdma (driver mailbox).
   - PSP ring and TMR.
   - All ten images, in the probe's order.
   - Set the flag.

   Then, every mode: SDMA0 golden settings and ring start, one fence;
   claim fill and copy only if it lands. Any PSP status other than 0
   declines the engine for the boot and records the status in V9XDDT.
   - Gate on M-VEYK4N: V9XDDP clean, DxDiag DirectDraw tests, mode
     switches, a DOS box return. The tier-0 DxDiag flicker (CPU drawing)
     is expected to change here. That expectation is untested.

   **Built 2026-12-07, run-checks passes, not yet run on M-VEYK4N.**
   - `engines\eng_soc15.c`, a new engine type `ATI_SOC15` (19). The
     Cezanne hook claims it with SOLID_FILL and SCREEN_COPY when the
     Phase 2 map is whole.
   - The first validation of a session does the load:
     - checks that the heap ends below the TMR (64 MiB) and that the
       carve-out's GPU high half covers both the heap and the window;
     - runs the PSP ring, SETUP_TMR, the ten LOAD_IP_FW and the ring
       destroy, then DisableGfxOff and PowerUpSdma;
     - records each step's status and poll count in
       `C:\V9XDIAG\V9XS15FW.TXT`.
   - The order differs from any one probe run: all ten images, then both
     SMU messages, then SDMA. Boot 62 loaded SDMA0 alone before
     PowerUpSdma; boots 63-88 loaded all ten and sent only DisableGfxOff.
     Each half is measured; the combination is not.
   - The outcome goes in a new shared-block word, `engine_firmware`,
     appended after `flip_cursor`. The 16-bit side zeroes it once a
     session; it is LOADED or FAILED, and a failure is not retried. So
     the shared block grew by 4 bytes. The HAL and V9XDISP.DRV must come
     from the same build, as before (the HAL checks dwSize).
   - Every mode: SDMA0 halted, the probe's ten golden settings, its ring
     sequence (32 KiB ring at window + 64 KiB, the read-pointer writeback
     and fence after it), one fence, and the engine is claimed only if it
     lands. Fences are read with HDP's read cache invalidated first, as
     the probe did. A timeout writes `V9XS15DM.TXT` and gives the engine
     up for the mode.
   - The PSP's ring, command and fence buffers are now at window offsets
     0-12 KiB, and the staging area at window + 1 MiB. They are no longer
     at the probe's 72-73 MiB. Whether the PSP takes them there is the
     first thing the boot shows.
   - The microcode added 524 KiB to V9XHAL.DLL (3,472,896 bytes).
     NOTICES.TXT names the green_sardine files. The row moved to
     `cezanne_engine16.c` (LEAFCODE), because the longer acceleration
     string took `_TEXT` 13 bytes over. `_TEXT` is now 57,197 bytes.
   - The risk section's warning applies from here: once installed, the
     PSP load runs the first time any program starts DirectDraw. The
     owner has to be told before this build goes on the machine.

4. **CP start in the HAL**: boot 88's sequence, MEC left running (the
   probe re-halted it; whether that is safe is a Phase 0 answer), and a
   SCRATCH_REG0 ring test. The engine claims nothing yet; the result goes
   in V9XDDT.
   - Gate: the ring test passes on every mode set and after a warm
     restart.
   - 3D then follows in its own plan (the parent's Phase 6).

   **Built 2026-12-07, run-checks passes, not yet run on M-VEYK4N.**
   Two changes from the text above:
   - The test runs once a session, not every mode: the probe found the
     CP's read pointer not reset by a second setup in one boot, and
     Linux's reset has not been tried here.
   - CE, PFP, ME and the MEC are halted again afterwards, as the probe
     left them, rather than left running.

   How it runs:
   - `gfx9_cp.c` (pure, `test_gfx9_cp.c` against boot 88's read-backs)
     builds the register list (broadcast, the 12 golden settings,
     constants_init, the CSIB) and the 1024-dword first program.
   - `gfx9_clear_state.c` is generated by
     `scripts\gen-cezanne-clear-state.ps1` from the probe's
     `renoir_gfx9_clear_state.inc`.
   - `eng_soc15.c` runs it after SDMA0 first validates, in the probe's
     order: broadcast, the GFXHUB list with the engine-17 invalidate,
     golden, constants, CSIB, RLC restart, ring resume, CE/PFP/ME
     unhalt, MEC unhalt, scratch test. The buffers are in the window: the
     hub page at +16 KiB, the ring at +128 KiB, the clear-state copy at
     +192 KiB.
   - The result goes in `C:\V9XDIAG\V9XS15CP.TXT` and the firmware word
     (CP_TRIED, CP_RAN). It does not change what DirectDraw uses. A
     V9XDDT entry was not added; the text file holds the same values.

   **Test order for the owner session:** the Phase 3 package first, then
   this one, so that a hang can be told apart. The CP test runs in the
   same DirectDraw start as the load.


Flips and vblank (the parent's Phase 5) need no engine and can run
alongside any phase here.

## Where it stands (2026-12-07)

Phases 1-4 and the parent's flips ran on M-VEYK4N at boots 90-92
([record](../decisions/2026-12-06-cezanne-psp-ring.md)): the load, SDMA0
running, the CP's ring test, 23 of 23 flips taken. Left, in order:

1. **Phase 3's gates.** Met at boots 100-101 (2026-12-07), except the
   DOS box:
   - V9XBLTX found SDMA 4's write pointer must not wrap (fixed,
     a3ba02df). After the fix it passes byte-exact at 1024x768x16 and
     800x600x16, after a V9XMSW mode switch, with 194 of 353 blits per
     run on the engine and no timeout.
   - Boot 92's whole snapshot: 19 of 21 V9XDDP blits on the engine.
   - The DOS box return is not yet recorded.
   - The owner's 800x600 glitch (ReBIOS's scaler) is still open.
   - The owner will update ReBIOS soon. The record lists what to
     compare after it.
2. **Phase 0's open questions:**
   - A second load in one boot: does the PSP refuse it, accept it, or
     wedge?
   - Whether CE, PFP, ME and the MEC can stay running.
   - The CP's read-pointer reset on a second setup, which the
     per-mode CP needs.
3. **3D** (the parent's Phase 6), in its own plan:
   [ati-cezanne-gfx9-3d.md](ati-cezanne-gfx9-3d.md), proposed.
4. **Merge to main**: Michael's call. "Not yet" as of 2026-12-06.

## Risks

- **The PSP inside a normal boot.** Until now every PSP command ran from
  a probe with the owner watching. Once the driver loads at DirectDraw
  start, a PSP fault hangs a session the owner did not start for a test.
  Phase 3 ships to M-VEYK4N only, with the owner told, until several
  boots pass.
- **The flag is lost.** If the HAL loads a second time in one boot, the
  outcome is Phase 0's first question. If that answer is "wedges", the
  flag needs a second check that reads the hardware.
- **One machine, weekends only.** Phases 1 and 2 need no machine. Phases
  0, 3 and 4 each need one owner session.

## Decisions for Michael

1. Placement in the HAL, as above. This is a design change: a new engine
   backend and a new shared-block field. **Approved 2026-12-07.**
2. The green_sardine microcode compiled into V9XHAL.DLL (about 517 KiB),
   as Carrizo's is. The alternative is files in the system directory,
   read at load time. **Approved 2026-12-07.**
3. Whether Phase 0's trim is worth an owner session, or the driver just
   does every step Linux does and the trim is skipped.
