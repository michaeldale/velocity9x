# Cezanne under ReBIOS: the DP link is up, its audio packets are off

Date: 2026-12-02. Machine: M-VEYK4N (computer T1L3F2), the WDMHDA#104
reporter's Ryzen 9 5900HX mini PC: display 1002:1638 rev C4 (subsystem
1002:0123) at 04:00.0, on our `vbe` package at 1024x768x16; HD Audio
function 1002:1637 bound to WDMHDA (driver dated 2026-11-24, no device
problem); DisplayPort to an AORUS FO48U. Windows 98 SE, booted through
ReBIOS. Remote help on (agent 0.20.1), driven over the relay. Record:
[GitHub 38](../issues/2026-12-01-github-38-display-audio-packets.md),
plan [display-audio-hdmi-dp.md](../plans/display-audio-hdmi-dp.md) Phase 6.

## The probe

`V9XRNAU.EXE` + `RNAU.VXD` (new: `tools/diag/renoir_audio_probe*.{asm,c}`,
`scripts/build-renoir-audio-probe.ps1`), built from 15c93800-dirty. It maps
the first 128 KiB of BAR5 and reads 211 registers twice: the DCCG audio
DTOs, the AZ controller block, and for each of the five DIG/DP stream
encoders their DIG front and back end, HDMI/AFMT and DP secondary-data
registers. Then, for audio endpoints 0-5, 63 indexed registers through
each endpoint's INDEX/DATA pair (the index saved and restored). Offsets
are Linux v6.12 `dcn_2_1_0_offset.h` indices plus `renoir_ip_offset.h`
DCN_BASE segments, times four; not checked against an AMD guide.

Identity check passed: `AZALIA_F0_CODEC_ROOT_PARAMETER_VENDOR_AND_DEVICE_ID`
(E318h) read 1002AA01, the codec id WDMHDA reads through CORB on this
machine. So the DCN offsets land on the right block. Exit 0, nothing
visible on screen reported. Dump:
[V9XRNAU.INI](../probe/2026-12-02-cezanne-audio-m-veyk4n/V9XRNAU.INI).
Field decodes below are from `dcn_2_1_0_sh_mask.h`.

## What it shows

The active output is DIG3 (fourth encoder):

| Register | Value | Fields |
| --- | --- | --- |
| DIG3_DIG_BE_EN_CNTL | 00000101 | DIG_ENABLE, DIG_SYMCLK_BE_ON |
| DIG3_DIG_BE_CNTL | 20000800 | DIG_MODE 0 (DP SST), FE source 8 (front end 3), HPD 2 |
| DP3_DP_LINK_CNTL | 00000110 | link training complete, link status 1 |
| DP3_DP_CONFIG | 00000003 | 4 lanes |
| DP3_DP_VID_STREAM_CNTL | 00010201 | video stream enabled and running |
| DP3_DP_VID_M | 6FD2 then 6FCF | moving: the link is live |
| **DP3_DP_SEC_CNTL** | **00000000** | **secondary-data stream and every packet type off** |
| DP3_DP_SEC_FRAMING4 | 20000000 | DP_SEC_AUDIO_MUTE_STATUS 1 |
| DP3_DP_SEC_AUD_N / _M | 00008000 / 0 | reset values |
| DIG3_AFMT_AUDIO_SRC_CONTROL | 00000000 | endpoint 0 selected (default) |
| DIG3_AFMT_CNTL | 00000100 | AFMT_AUDIO_CLOCK_ON |
| DCCG_AUDIO_DTO1_PHASE / _MODULE | 0 / 1 | unprogrammed |
| DCCG_AUDIO_DTO_SOURCE | 00000030 | DCCG_AUDIO_DTO_SEL 3 |

The other four encoders have DIG_ENABLE 0 (DIG_BE_EN_CNTL 00000100, only
the symbol-clock bit) and no video stream.

Endpoints, through INDEX/DATA:

- Endpoints 0-3: converter format 0011h (48 kHz, 16-bit, 2 channels),
  stream/channel 50h (stream 5), digital converter enabled. That is
  WDMHDA's setup of all four connected pins, matching its log; so the
  codec's converters 02, 04, 06, 08 are endpoints 0-3, and Linux's
  connected pin 09 is endpoint 3.
- Configuration default 185600F0 on 0-3 and 585600F0 on 4-5: the Linux
  codec dump's pin defaults (four connected, two N/A).
- `HOT_PLUG_CONTROL` (54h) 0 on every endpoint: AUDIO_ENABLED clear.
- `RESPONSE_PIN_SENSE` 7FFFFFFF: presence detect clear.
- `SINK_INFO0-8` all zero: no ELD.
- Every endpoint's index read 0 before and was put back.

## Hypotheses

- **1, the BIOS leaves audio off: confirmed on this machine.** The DP
  link and video stream run, but no secondary-data packets go out, the
  DP audio DTO is unprogrammed, no endpoint is marked audio-enabled and
  no ELD is loaded. WDMHDA's samples reach the codec's converters and stop
  there. Under Linux the amdgpu driver does all of this; under Windows 98
  nothing does.
- **2, DVI-mode HDMI: does not apply.** The link is DP SST. Audio on DP is
  secondary-data packets, enabled in `DP_SEC_CNTL` on a live stream
  (Linux `dcn10_stream_encoder.c` `enc1_se_dp_audio_enable` /
  `enc1_se_enable_dp_audio`), with `DP_SEC_AUD_N`, the AFMT audio source
  and DTO1 set first (`enc1_se_dp_audio_setup` /
  `enc1_se_setup_dp_audio`, `dce_audio.c` `dce_aud_wall_dto_setup`). No
  re-train should be needed. Not yet tried.
- **3, an ELD is needed: open for other drivers.** WDMHDA ignores pin
  sense and the ELD (Drew, GitHub 38), so for WDMHDA the packet enable
  alone should decide it.

## Next

A write probe on this machine, owner listening: program DTO1 for DP,
`DP_SEC_AUD_N`, `AFMT_AUDIO_SRC_SELECT` to endpoint 3, set
`AUDIO_ENABLED` on endpoint 3, then turn on `DP_SEC_STREAM_ENABLE` with
the audio packets, while WDMHDA plays a tone. The register list is to be
taken from Linux's DCN 2.1 path and written up before it runs. Not done:
it changes display state on someone else's machine, so it waits for
Michael's go-ahead.
