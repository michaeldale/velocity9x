#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <ddraw.h>

#include "probe_lock.h"

/*
 * V9XALIAS.EXE 7|8|9: through which mapping of the card's memory a texture
 * is written, and how that mapping is typed (2027-01-01).
 *
 * On the i5-4570 a write through DirectX 9's LockRect runs at the speed of
 * uncached memory and one through DirectX 7's Lock does not
 * (docs\issues\2027-01-01-hd4600-dx9-dynamic-texture-writes-slow.md). That
 * PC write-combines by page-table entry, so a second mapping of the same
 * memory would not have it. This reads the entries.
 *
 *   Lock rows  the address a lock returns, its page-table entry, and the
 *              cycles a byte of 16-bit and 32-bit writes there
 *   Time rows  the cycles a byte of an upload the runtime does itself
 *   Map rows   every run of pages in this process that maps the aperture:
 *              linear address, pages, physical address, type bits, and how
 *              many of the pages have been written (the Dirty bit). A
 *              mapping whose count grows across an upload carried it.
 *   Same row   a word written through the lock's address, read through the
 *              driver's mapping of the same physical page
 *
 * Needs PFRM.VXD (scripts\build-page-frames.ps1) in C:\V9XDIAG, since ring
 * 3 cannot read the page tables. Writes nothing but its own textures.
 * Appends to C:\V9XDIAG\V9XALIAS.TXT.
 */

#define OUT_PATH "C:\\V9XDIAG\\V9XALIAS.TXT"
#define PFRM_PATH "\\\\.\\C:\\V9XDIAG\\PFRM.VXD"
#define PFRM_COPY 1ul
#define PFRM_PAGES 8192ul
#define PAGE_TABLE 1024ul

#define PTE_PRESENT 0x001ul
#define PTE_DIRTY   0x040ul
/* Present, writable, user, PWT, PCD and, in a 4 KiB entry, PAT. */
#define PTE_TYPE    0x09ful
#define PTE_FRAME   0xfffff000ul
/* The HD 4600's aperture is 256 MiB, so aligned to it. */
#define APERTURE_MASK 0xf0000000ul

/* The pages looked through: above the DOS box, below the page tables. */
#define SCAN_FIRST 0x00400ul
#define SCAN_END   0xff000ul

#define EDGE 256u
#define BYTES ((DWORD)EDGE * EDGE * 2ul)
#define ROUNDS 20u

#define FMT_X8R8G8B8 22u
#define FMT_R5G6B5 23u
#define FMT_L16 81u
#define POOL_DEFAULT 0u
#define POOL_MANAGED 1u
#define POOL_SYSTEMMEM 2u
#define USAGE_DYNAMIC 0x200ul

#define COM_RELEASE 2
#define RES_PRELOAD 9
#define D3D8_CREATE_DEVICE 15
#define DEV8_CREATE_TEXTURE 20
#define DEV8_UPDATE_TEXTURE 29
#define TEX8_LOCK_RECT 16
#define D3D9_CREATE_DEVICE 16
#define DEV9_CREATE_TEXTURE 23
#define DEV9_UPDATE_TEXTURE 31
#define TEX9_LOCK_RECT 19

#define VT(object, slot, type) ((type)((*(void ***)(object))[slot]))

typedef struct { INT pitch; void *bits; } LOCKED;
typedef void *(WINAPI *CREATE)(UINT);
typedef HRESULT (WINAPI *CREATE_DEVICE)(void *, UINT, UINT, HWND, DWORD,
                                        void *, void **);
typedef HRESULT (WINAPI *TEXTURE8)(void *, UINT, UINT, UINT, DWORD, UINT,
                                   UINT, void **);
typedef HRESULT (WINAPI *TEXTURE9)(void *, UINT, UINT, UINT, DWORD, UINT,
                                   UINT, void **, void *);
typedef HRESULT (WINAPI *UPDATE)(void *, void *, void *);
typedef HRESULT (WINAPI *LOCKRECT)(void *, UINT, LOCKED *, const RECT *,
                                   DWORD);
typedef HRESULT (WINAPI *UNLOCKRECT)(void *, UINT);
typedef HRESULT (WINAPI *DIRTYRECT)(void *, const RECT *);
typedef void (WINAPI *PRELOAD)(void *);
typedef ULONG (WINAPI *RELEASE)(void *);
typedef HRESULT (WINAPI *CREATEDD)(GUID *, LPDIRECTDRAW *, IUnknown *);

static FILE *out;
static HANDLE pfrm;
static DWORD entries[PFRM_PAGES];
static DWORD aperture;
/* A word of the driver's own mapping and its physical address. */
static DWORD own_linear;
static DWORD own_physical;

static unsigned __int64 cycles(void);
#pragma aux cycles = ".586" "rdtsc" value [edx eax] modify exact [eax edx];

static int copy_entries(DWORD page, DWORD count, DWORD *to)
{
    DWORD request[2];
    DWORD got = 0ul;

    request[0] = page;
    request[1] = count;
    return DeviceIoControl(pfrm, PFRM_COPY, request, sizeof(request), to,
                           count * 4ul, &got, 0) && got == count * 4ul;
}

static DWORD entry_of(DWORD linear)
{
    DWORD entry = 0ul;

    return copy_entries(linear >> 12, 1ul, &entry) ? entry : 0xfffffffful;
}

/* IA32_PAT's entry number for a 4 KiB page: PAT, PCD, PWT. */
static unsigned pat_index(DWORD entry)
{
    return (unsigned)(((entry >> 5) & 4ul) | ((entry >> 3) & 3ul));
}

static void map_row(const char *when, DWORD linear, DWORD pages,
                    DWORD physical, DWORD type, DWORD dirty)
{
    fprintf(out, "Map %-16s linear=%08lx pages=%05lx physical=%08lx "
            "type=%03lx pat=%u written=%lu\n", when, linear, pages, physical,
            type, pat_index(type), dirty);
}

static void maps(const char *when)
{
    DWORD page;
    DWORD first = 0ul, pages = 0ul, frame = 0ul, type = 0ul, dirty = 0ul;
    DWORD failed = 0ul;

    for (page = SCAN_FIRST; page < SCAN_END; page += PFRM_PAGES) {
        DWORD count = SCAN_END - page;
        DWORD i;

        if (count > PFRM_PAGES) {
            count = PFRM_PAGES;
        }
        if (!copy_entries(page, count, entries)) {
            /* Refused whole where any page table in it is missing, so a
             * page table at a time; a missing one maps nothing. */
            ZeroMemory(entries, sizeof(entries));
            for (i = 0ul; i < count; i += PAGE_TABLE) {
                DWORD some = count - i < PAGE_TABLE ? count - i : PAGE_TABLE;

                if (!copy_entries(page + i, some, entries + i)) {
                    ZeroMemory(entries + i, some * 4ul);
                    ++failed;
                }
            }
        }
        for (i = 0ul; i < count; ++i) {
            DWORD e = entries[i];
            int in = (e & PTE_PRESENT) != 0ul &&
                     (e & APERTURE_MASK) == aperture;

            if (pages != 0ul &&
                (!in || (e & PTE_TYPE) != type ||
                 (e & PTE_FRAME) != frame + (pages << 12))) {
                map_row(when, first << 12, pages, frame, type, dirty);
                pages = 0ul;
            }
            if (!in) {
                continue;
            }
            if (pages == 0ul) {
                first = page + i;
                frame = e & PTE_FRAME;
                type = e & PTE_TYPE;
                dirty = 0ul;
            }
            ++pages;
            dirty += (e & PTE_DIRTY) != 0ul ? 1ul : 0ul;
        }
    }
    if (pages != 0ul) {
        map_row(when, first << 12, pages, frame, type, dirty);
    }
    fprintf(out, "Map %-16s end, page tables missing=%lu\n", when, failed);
    fflush(out);
}

/* Hundredths of a cycle a byte to write the texture, `unit` bytes a time. */
static DWORD write_cost(void *bits, INT pitch, unsigned unit)
{
    unsigned __int64 started = cycles();
    unsigned round, y, x;

    for (round = 0u; round < ROUNDS; ++round) {
        for (y = 0u; y < EDGE; ++y) {
            BYTE *row = (BYTE *)bits + (INT)y * pitch;

            if (unit == 2u) {
                volatile WORD *to = (volatile WORD *)row;

                for (x = 0u; x < EDGE; ++x) {
                    to[x] = (WORD)(x + round);
                }
            } else {
                volatile DWORD *to = (volatile DWORD *)row;

                for (x = 0u; x < EDGE / 2u; ++x) {
                    to[x] = x + round;
                }
            }
        }
    }
    return (DWORD)((cycles() - started) * 100u / (BYTES * ROUNDS));
}

static void lock_row(const char *name, void *bits, INT pitch, DWORD entry,
                     DWORD cost16, DWORD cost32)
{
    fprintf(out, "Lock %-16s linear=%08lx pitch=%ld entry=%08lx pat=%u "
            "write16=%lu.%02lu write32=%lu.%02lu\n", name, (DWORD)bits,
            (long)pitch, entry, pat_index(entry), cost16 / 100ul,
            cost16 % 100ul, cost32 / 100ul, cost32 % 100ul);
    fflush(out);
}

/*
 * DirectDraw's own record of its second mapping: phaiHeapAliases in the
 * global object (DDRAWI.H, 98 DDK: offset 5E4h; HEAPALIASINFO is a
 * reference count, flags, a heap count and a pointer to HEAPALIAS rows of
 * fpVidMem, lpAlias, dwAliasSize). Private, so printed to be checked
 * against the Map rows. An interface is {vtable, local}, a local object
 * {more, global}.
 */
#define GBL_HEAP_ALIASES 0x5e4ul

static DWORD global_object;

static void alias_record(const char *when)
{
    const DWORD *info;
    const DWORD *heap;
    DWORD i;

    if (global_object == 0ul ||
        IsBadReadPtr((void *)(global_object + GBL_HEAP_ALIASES), 4u)) {
        fprintf(out, "Alias %-15s no global object\n", when);
        return;
    }
    info = *(const DWORD **)(global_object + GBL_HEAP_ALIASES);
    fprintf(out, "Alias %-15s global=%08lx info=%08lx\n", when,
            global_object, (DWORD)info);
    if (info == 0 || IsBadReadPtr(info, 16u)) {
        return;
    }
    fprintf(out, "Alias %-15s refs=%lu flags=%lx heaps=%lu rows=%08lx\n",
            when, info[0], info[1], info[2], info[3]);
    heap = (const DWORD *)info[3];
    for (i = 0ul; i < info[2] && i < 8ul; ++i, heap += 3) {
        if (IsBadReadPtr(heap, 12u)) {
            return;
        }
        fprintf(out, "Alias %-15s heap%lu vidmem=%08lx alias=%08lx "
                "bytes=%08lx\n", when, i, heap[0], heap[1], heap[2]);
    }
}

/* One DirectDraw lock of a texture in video memory. The plain lock holds
 * the Win16 lock, so nothing is written to the file until it is given up. */
static int ddraw_lock(LPDIRECTDRAWSURFACE surface, const char *name,
                      DWORD flags, int keep)
{
    DDSURFACEDESC desc;
    DWORD entry, cost16, cost32;
    HRESULT hr;

    ZeroMemory(&desc, sizeof(desc));
    desc.dwSize = sizeof(desc);
    hr = surface->lpVtbl->Lock(surface, 0, &desc, DDLOCK_WAIT | flags, 0);
    if (hr != 0) {
        fprintf(out, "Lock %-16s hr=%08lx\n", name, hr);
        return 0;
    }
    cost16 = write_cost(desc.lpSurface, desc.lPitch, 2u);
    cost32 = write_cost(desc.lpSurface, desc.lPitch, 4u);
    entry = entry_of((DWORD)desc.lpSurface);
    surface->lpVtbl->Unlock(surface, 0);
    if (keep) {
        own_linear = (DWORD)desc.lpSurface;
        own_physical = (entry & PTE_FRAME) | (own_linear & 0xffful);
        aperture = entry & APERTURE_MASK;
    }
    lock_row(name, desc.lpSurface, desc.lPitch, entry, cost16, cost32);
    return 1;
}

/* The driver's mapping, from a plain DirectDraw lock; with `both`, the same
 * texture locked as the Direct3D 8 and 9 runtimes lock. */
static int ddraw_part(HWND window, int both)
{
    CREATEDD create = (CREATEDD)GetProcAddress(LoadLibraryA("DDRAW.DLL"),
                                               "DirectDrawCreate");
    LPDIRECTDRAW dd = 0;
    LPDIRECTDRAWSURFACE surface = 0;
    DDSURFACEDESC desc;
    HRESULT hr;
    int ok;

    if (create == 0 || create(0, &dd, 0) != 0) {
        fprintf(out, "DirectDraw none\n");
        return 0;
    }
    global_object = ((DWORD **)dd)[1][1];
    alias_record("created");
    dd->lpVtbl->SetCooperativeLevel(dd, window, DDSCL_NORMAL);
    ZeroMemory(&desc, sizeof(desc));
    desc.dwSize = sizeof(desc);
    desc.dwFlags = DDSD_CAPS | DDSD_WIDTH | DDSD_HEIGHT | DDSD_PIXELFORMAT;
    desc.dwWidth = EDGE;
    desc.dwHeight = EDGE;
    desc.ddsCaps.dwCaps = DDSCAPS_TEXTURE | DDSCAPS_VIDEOMEMORY;
    desc.ddpfPixelFormat.dwSize = sizeof(desc.ddpfPixelFormat);
    desc.ddpfPixelFormat.dwFlags = DDPF_RGB;
    desc.ddpfPixelFormat.dwRGBBitCount = 16;
    desc.ddpfPixelFormat.dwRBitMask = 0xf800ul;
    desc.ddpfPixelFormat.dwGBitMask = 0x07e0ul;
    desc.ddpfPixelFormat.dwBBitMask = 0x001ful;
    hr = dd->lpVtbl->CreateSurface(dd, &desc, &surface, 0);
    if (hr != 0) {
        fprintf(out, "DirectDraw texture hr=%08lx\n", hr);
        dd->lpVtbl->Release(dd);
        return 0;
    }
    alias_record("surface");
    ok = ddraw_lock(surface, "dd-plain", DDLOCK_WRITEONLY, 1);
    if (ok && both) {
        maps("dd-plain");
        (void)ddraw_lock(surface, "dd-nosyslock",
                         DDLOCK_WRITEONLY | DDLOCK_NOSYSLOCK, 0);
        maps("dd-nosyslock");
    }
    surface->lpVtbl->Release(surface);
    dd->lpVtbl->Release(dd);
    return ok;
}

static HRESULT make_texture(int version, void *device, DWORD usage,
                            UINT format, UINT pool, void **texture)
{
    *texture = 0;
    return version == 9
        ? VT(device, DEV9_CREATE_TEXTURE, TEXTURE9)(
              device, EDGE, EDGE, 1u, usage, format, pool, texture, 0)
        : VT(device, DEV8_CREATE_TEXTURE, TEXTURE8)(
              device, EDGE, EDGE, 1u, usage, format, pool, texture);
}

/* A word through the lock, read at the driver's address for that page. */
static void same_row(const char *name, DWORD linear, DWORD entry)
{
    DWORD physical = (entry & PTE_FRAME) | (linear & 0xffful);
    DWORD mine = own_linear + (physical - own_physical);
    DWORD my_entry = entry_of(mine);
    DWORD word = 0x5ac31e97ul;
    DWORD back = 0ul;

    if ((my_entry & PTE_PRESENT) != 0ul &&
        (my_entry & PTE_FRAME) == (entry & PTE_FRAME)) {
        *(volatile DWORD *)linear = word;
        /* A locked instruction empties the write-combining buffers. */
        (void)InterlockedExchange((LONG *)&back, 0l);
        back = *(volatile DWORD *)mine;
    }
    fprintf(out, "Same %-16s physical=%08lx driver=%08lx entry=%08lx "
            "pat=%u %s\n", name, physical, mine, my_entry,
            pat_index(my_entry), back == word ? "same memory" : "NOT SHOWN");
}

static void lock_part(int version, void *device, const char *name,
                      UINT format)
{
    int slot = version == 9 ? TEX9_LOCK_RECT : TEX8_LOCK_RECT;
    void *texture;
    LOCKED locked;
    DWORD entry, cost16, cost32;
    HRESULT hr = make_texture(version, device, USAGE_DYNAMIC, format,
                              POOL_DEFAULT, &texture);

    if (hr == 0) {
        hr = VT(texture, slot, LOCKRECT)(texture, 0u, &locked, 0, 0ul);
    }
    if (hr != 0) {
        fprintf(out, "Lock %-16s hr=%08lx\n", name, hr);
    } else {
        cost16 = write_cost(locked.bits, locked.pitch, 2u);
        cost32 = write_cost(locked.bits, locked.pitch, 4u);
        entry = entry_of((DWORD)locked.bits);
        lock_row(name, locked.bits, locked.pitch, entry, cost16, cost32);
        same_row(name, (DWORD)locked.bits, entry);
        VT(texture, slot + 1, UNLOCKRECT)(texture, 0u);
    }
    if (texture != 0) {
        VT(texture, COM_RELEASE, RELEASE)(texture);
    }
}

static void fill(int version, void *texture, unsigned round)
{
    int slot = version == 9 ? TEX9_LOCK_RECT : TEX8_LOCK_RECT;
    LOCKED locked;
    unsigned y, x;

    if (VT(texture, slot, LOCKRECT)(texture, 0u, &locked, 0, 0ul) != 0) {
        return;
    }
    for (y = 0u; y < EDGE; ++y) {
        WORD *row = (WORD *)((BYTE *)locked.bits + (INT)y * locked.pitch);

        for (x = 0u; x < EDGE; ++x) {
            row[x] = (WORD)(x + y + round);
        }
    }
    VT(texture, slot + 1, UNLOCKRECT)(texture, 0u);
}

/* UpdateTexture from system memory to the card, all of it dirty. */
static void update_part(int version, void *device)
{
    int slot = version == 9 ? TEX9_LOCK_RECT : TEX8_LOCK_RECT;
    int update = version == 9 ? DEV9_UPDATE_TEXTURE : DEV8_UPDATE_TEXTURE;
    void *from, *to;
    unsigned __int64 spent = 0u;
    HRESULT hr;
    unsigned round;
    DWORD cost;

    hr = make_texture(version, device, 0ul, FMT_R5G6B5, POOL_SYSTEMMEM,
                      &from);
    if (hr == 0) {
        hr = make_texture(version, device, 0ul, FMT_R5G6B5, POOL_DEFAULT,
                          &to);
        if (hr == 0) {
            fill(version, from, 1u);
            for (round = 0u; round < ROUNDS && hr == 0; ++round) {
                unsigned __int64 started;

                VT(from, slot + 2, DIRTYRECT)(from, 0);
                started = cycles();
                hr = VT(device, update, UPDATE)(device, from, to);
                spent += cycles() - started;
            }
            VT(to, COM_RELEASE, RELEASE)(to);
        }
        VT(from, COM_RELEASE, RELEASE)(from);
    }
    cost = (DWORD)(spent * 100u / (BYTES * ROUNDS));
    fprintf(out, "Time %-16s hr=%08lx cycles-a-byte=%lu.%02lu\n",
            "update-texture", hr, cost / 100ul, cost % 100ul);
}

/* A managed texture, written and sent to the card by PreLoad; only the
 * PreLoad is timed. */
static void managed_part(int version, void *device)
{
    void *texture;
    unsigned __int64 spent = 0u;
    HRESULT hr = make_texture(version, device, 0ul, FMT_R5G6B5, POOL_MANAGED,
                              &texture);
    unsigned round;
    DWORD cost;

    for (round = 0u; round < ROUNDS && hr == 0; ++round) {
        unsigned __int64 started;

        fill(version, texture, round);
        started = cycles();
        VT(texture, RES_PRELOAD, PRELOAD)(texture);
        spent += cycles() - started;
    }
    if (texture != 0) {
        VT(texture, COM_RELEASE, RELEASE)(texture);
    }
    cost = (DWORD)(spent * 100u / (BYTES * ROUNDS));
    fprintf(out, "Time %-16s hr=%08lx cycles-a-byte=%lu.%02lu\n",
            "managed-preload", hr, cost / 100ul, cost % 100ul);
}

static void *make_device(int version, HWND window, void **device)
{
    CREATE create = (CREATE)GetProcAddress(
        LoadLibraryA(version == 9 ? "D3D9.DLL" : "D3D8.DLL"),
        version == 9 ? "Direct3DCreate9" : "Direct3DCreate8");
    HDC dc = GetDC(0);
    DWORD format = GetDeviceCaps(dc, BITSPIXEL) == 16 ? FMT_R5G6B5
                                                      : FMT_X8R8G8B8;
    /* D3DPRESENT_PARAMETERS, 13 DWORDs in 8 and 14 in 9, which has a
     * multisample quality before the swap effect. Windowed, one back
     * buffer, D3DSWAPEFFECT_DISCARD. */
    DWORD pp[14];
    unsigned at = version == 9 ? 6u : 5u;
    void *d3d;
    HRESULT hr;

    ReleaseDC(0, dc);
    *device = 0;
    d3d = create != 0 ? create(version == 9 ? 32u : 220u) : 0;
    if (d3d == 0) {
        fprintf(out, "Device no runtime\n");
        return 0;
    }
    ZeroMemory(pp, sizeof(pp));
    pp[0] = 320ul;
    pp[1] = 240ul;
    pp[2] = format;
    pp[3] = 1ul;
    pp[at] = 1ul;
    pp[at + 1u] = (DWORD)window;
    pp[at + 2u] = 1ul;
    hr = VT(d3d, version == 9 ? D3D9_CREATE_DEVICE : D3D8_CREATE_DEVICE,
            CREATE_DEVICE)(d3d, 0u, 1u, window, 0x20ul, pp, device);
    fprintf(out, "Device version=%d format=%lu hr=%08lx\n", version, format,
            hr);
    return d3d;
}

int main(int argc, char **argv)
{
    int version = argc > 1 ? atoi(argv[1]) : 7;
    void *d3d, *device;
    HWND window;

    if (!v9x_probe_lock_take()) {
        return 4;
    }
    CreateDirectoryA("C:\\V9XDIAG", 0);
    out = fopen(OUT_PATH, "a");
    if (out == 0) {
        return 2;
    }
    fprintf(out, "V9XALIAS %d\n", version);
    pfrm = CreateFileA(PFRM_PATH, 0ul, 0ul, 0, OPEN_EXISTING,
                       FILE_FLAG_DELETE_ON_CLOSE, 0);
    if (pfrm == INVALID_HANDLE_VALUE) {
        fprintf(out, "PFRM.VXD did not load: %lu\n", GetLastError());
        fclose(out);
        return 3;
    }
    window = CreateWindowExA(0ul, "STATIC", "V9XALIAS", WS_POPUP | WS_VISIBLE,
                             0, 0, 320, 240, 0, 0, GetModuleHandleA(0), 0);
    if (ddraw_part(window, version == 7) && version != 7) {
        maps("before-d3d");
        d3d = make_device(version, window, &device);
        if (device != 0) {
            alias_record("device");
            maps("device");
            update_part(version, device);
            maps("update-texture");
            managed_part(version, device);
            maps("managed-preload");
            lock_part(version, device, "dynamic-565", FMT_R5G6B5);
            maps("dynamic-565");
            if (version == 9) {
                lock_part(version, device, "dynamic-l16", FMT_L16);
                maps("dynamic-l16");
            }
            VT(device, COM_RELEASE, RELEASE)(device);
        }
        if (d3d != 0) {
            VT(d3d, COM_RELEASE, RELEASE)(d3d);
        }
    }
    CloseHandle(pfrm);
    fprintf(out, "Done %d\n\n", version);
    fclose(out);
    return 0;
}
