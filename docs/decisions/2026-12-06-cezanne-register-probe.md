# Cezanne register probe (Phase 2): 512 MiB carve-out, engines halted, microcode ports read all ones, the PSP looks alive

Date: 2026-12-06. Machine: M-VEYK4N (Cezanne 1002:1638 rev C4, Ryzen 9
5900HX, ReBIOS, Windows 98 SE), boot 58, on the ati package's tier-0
Cezanne row (branch `cezanne-native`), 1024x768x16. Plan:
[ati-renoir-cezanne-gfx9.md](../plans/ati-renoir-cezanne-gfx9.md) Phase 2.

## The probe

Not the separate RNMM the plan named: `V9XRNAU` (RNAU.VXD), already a
whitelisted read-only BAR5 reader for this chip, now maps the whole
512 KiB BAR5 and reads 69 more registers: NBIO's RCC_CONFIG_MEMSIZE,
SDMA0, GRBM/CP/RLC, the GC hub's and MMHUB's MC registers, and the PSP
mailbox (MP0 C2PMSG_33-103). Offsets: Linux v6.12 `gc_9_0`, `mmhub_1_0`,
`sdma0_4_0`, `mp_12_0_0` and `nbio_7_0` indices plus
`renoir_ip_offset.h` segments (GC 2000h/A000h, SDMA0 1260h, MP0 16000h,
MMHUB 1A000h, NBIF 0D20h), times four. Each register read twice, nothing
written but the audio endpoint index the tool already restores. The owner
was told a GC read could hang the machine; it did not.

Result: [V9XRNAU-b58-engines.INI](../probe/2026-12-02-cezanne-audio-m-veyk4n/V9XRNAU-b58-engines.INI).

## What it shows

| Question (plan Phase 2) | Read | Reading |
| --- | --- | --- |
| BARs | BAR0 E000000Ch, BAR2 F000000Ch (both 64-bit prefetchable, high halves 0), BAR4 F001h (I/O), BAR5 F0600000h | Sizes not read (sizing writes config space) |
| Carve-out size | RCC_CONFIG_MEMSIZE 200h | 512 MiB (VBE reports 48 MiB) |
| Where | MC_VM_FB_LOCATION_BASE/TOP F400h/F41Fh, FB_OFFSET 7F0h, the same in GC hub and MMHUB | GPU F4_0000_0000-F4_1FFF_FFFF, as Carrizo's; FB_OFFSET 7F0h in Linux's 16 MiB units is system address 7_F000_0000 (31.75 GiB), above 4 GiB: Windows 98 reaches it only through BAR0 |
| System aperture, AGP | 3D0000h-3D0800h (x 256 KiB = the carve-out); AGP base/bot/top 0 | Physical mode over the carve-out, no AGP window |
| VMID 0 | VM_CONTEXT0_CNTL 007FFE80h in both hubs | Context 0 not enabled; MMHUB MX_L1_TLB_CNTL 2501h |
| GFX powered | GRBM_STATUS 3028h, GRBM_STATUS2 8, GB_ADDR_CONFIG 24000011h | Readable and idle: GFX is on with no driver telling the SMU |
| CP, RLC, SDMA halted | CP_ME_CNTL 15000000h (ME, PFP, CE halt), CP_MEC_CNTL 50000000h, RLC_CNTL 0, SDMA0_F32_CNTL 1 | Everything halted, as on Carrizo |
| Microcode ports | SDMA0_UCODE_ADDR, CP_PFP/ME/CE/MEC_UCODE_ADDR, RLC_GPM_UCODE_ADDR all FFFFFFFFh | Neighbouring registers read real values, so these read as all ones on purpose or are blocked. Consistent with the PSP having protected the direct load ports; not proven (they may simply be write-only, which a write probe would tell) |
| PSP | C2PMSG_81 11EA7Fh then 11EABDh between the two reads; C2PMSG_64 80000000h; C2PMSG_58/59 0011027Bh; C2PMSG_35/36 FFFFFFFFh | C2PMSG_81 counting looks like a live secure OS heartbeat (unverified reading); C2PMSG_64 bit 31 is where Linux's psp_v12_0 waits for the ring's ready flag |
| SDMA0 | VERSION 401h, STATUS_REG 46DEE557h, GFX_RB_CNTL 40000h | Halted, ring disabled |

## What it means

The plan's Phase 3 (load SDMA0's microcode through SDMA0_UCODE_ADDR/DATA,
as on Carrizo) now looks unlikely to work: the ports read all ones and the
PSP appears to be running. Linux loads Renoir firmware through the PSP by
default. Only a write test settles it: write SDMA0_UCODE_ADDR (SDMA0 is
halted) and see whether anything reads back. That is a write probe, and
plan decision 2 (write the PSP path, or stay at tier 0 plus display hooks)
follows from its answer.

Not read: BAR sizes, GC golden registers, the SMU's GFXOFF state (GFX was
on here), clocks.

## The write test: the port does not take a write (boot 59)

`V9XRNAE ucode` (new mode; RNAE.VXD's whitelist gained SDMA0_UCODE_ADDR,
BAR5 4980h, and nothing beside it): read, write 0, write 10h, write 0,
each read back, SDMA0 halted
([V9XRNAE-b58-ucode.INI](../probe/2026-12-02-cezanne-audio-m-veyk4n/V9XRNAE-b58-ucode.INI);
the name says b58, the machine had restarted to boot 59 at about 03:24
UTC, five minutes before the test, not because of it). Every read before
and after every write: FFFFFFFFh. No hang, no restart, the agent kept
answering.

So SDMA0's direct microcode port neither reads nor holds a value from
Windows 98 on this machine, while SDMA0's other registers read real
values. With the PSP apparently running, that matches Linux's choice of
PSP loading on Renoir: direct loading, Carrizo's way, is not available
here. The plan's Phase 3 as written cannot proceed; decision 2 (write the
PSP path, or keep the chip at tier 0 plus display hooks) is now the next
step, and it is Michael's.

Not tried: the other engines' ports (CP, RLC), which read FFFFFFFFh the
same way; a write after an SMU or PSP message.
