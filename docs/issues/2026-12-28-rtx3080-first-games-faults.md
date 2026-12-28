# RTX 3080: faults in the first Direct3D games

**Status: open, reported only.** By the owner of M-Y594FB in the remote-help
chat, 2026-12-28 (GitHub issue 89).

Machine: GeForce RTX 3080 `10DE:2216`, Windows 98 SE, `nvidia` driver from
the tree of `a731a36b7`, boot 41, NVIDIA's firmware files fetched by the
owner. FIFA 2000 plays on the same boot
([record](../decisions/2026-12-28-ga102-direct3d-7.md)).

1. **Half-Life, Direct3D:** runs, with "some whitish glitches (artifacting)
   here and there during gameplay". One Direct3D context, about a minute.
   No engine fault. No picture of it yet.
2. **Mortal Kombat 4 and Disney's Tarzan: no Direct3D.** F6 should switch to
   it. Mortal Kombat 4 answers "Direct3D not available", Tarzan "Direct3D not
   available. It conflicts with a previous mode". Neither made a Direct3D
   context. Both run in a window with software drawing, and show black full
   screen; that was so before this driver had Direct3D. Which capability or
   mode they miss is not known.
3. **3DMark 99, "bump mapping, emboss, 1 pass"** is shown as unsupported and
   skipped, as the owner remembers its name. Which capability it asks for has
   not been looked up, so it may be right.

Not looked at yet. For 1, a screenshot of the glitches and the refused
batches; for 2, a trace of what the games ask DirectDraw before giving up.
