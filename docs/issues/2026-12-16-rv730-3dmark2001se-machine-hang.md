# HD 4670 (RV730): the machine went silent 30 seconds into 3DMark 2001 SE

Filed 2026-12-16. Machine M-0Q9BFK, Radeon HD 4670 `1002:9490`, Windows 98 SE,
boot 11. Driver: `32d969aa-dirty`, committed as `d82f4875`. Open.

## What happened

1. On boot 10 every release probe passed at 16 and 32 bpp, under DirectX 6.1
   ([record](../decisions/2026-12-16-rv730-hd4670-direct3d.md)).
2. DirectX 9.0c (`4.09.00.0904`) was installed and the machine restarted to
   boot 11. 3DMark 2001 SE and its build 330 patch were installed.
3. The benchmark was started at its defaults (1024x768, 32-bit colour and
   textures, D3D software T&L) at about 10:45:57 UTC.
4. `V9XTRACE -grab:500x10` was run during the benchmark and returned 0.
5. The agent was last heard from at 10:46:30 UTC. It had not returned after
   more than 12 minutes, longer than the 6.3 the HD 2600 XT's whole run took.

Nobody has seen the screen. That the machine hung is inferred from the agent's
silence.

## Not known

The cause. No log has been read: the machine needs a power cycle first. The
CP's waits are bounded, so a stuck engine alone should have ended in a refused
Direct3D and not a silent machine.

Untested candidates:

- **Linux's golden registers for this chip were left out.** `rv770.c` writes
  `r7xx_golden_registers`, `r7xx_golden_dyn_gpr_registers`,
  `rv730_golden_registers` and `rv730_mgcg_init` before `rv770_gpu_init`. Some
  are in our table already (900Ch, 88C4h, 8B20h, 8BCCh). 8D00h, 8D04h, the rest
  of 9058h, the MC and HDP ones and the clock gating are not.
  `CGTS_SYS_TCC_DISABLE` (3F90h) and its user twin (3F94h), which Linux clears,
  are left as the BIOS had them because they are outside the ring's range.
- **DirectX 9.0c.** Its runtime takes driver paths the probes skipped under
  6.1 (V9XD32's T17, T19 and T24).
- **The frame grab**, armed while the benchmark was running and close to the
  last contact.
- **Load.** The probes are short. This was the first sustained drawing on the
  card; its clocks, power and memory state have not been read.

## Golden registers added, not run (2026-12-16)

`v9x_r6_3d_golden_table` now holds Linux's four lists, entry for entry, less
`SX_MISC` (in the default state already) and the display-audio registers 7300h
and 733Ch, plus the two `CGTS_SYS` clears. `r6_cp.c` writes them by MMIO with
the CP halted, before the microcode, on the RV730 only. The gate passes. The
build has run on no machine, and nothing shows yet that their absence caused
the hang.

## Next

After a power cycle, before any 3D: read `V9XDDT.TXT`, `V9XTRAIL.TXT`,
`V9XSNAP.INI` and, if it exists, `V9XR6CP.TXT`. Then the build
with the golden registers, the probes again under DirectX 9.0c, and the
benchmark without grabs.
