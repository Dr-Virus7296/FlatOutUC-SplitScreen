#!/usr/bin/env python3
"""Builds d3d9.dll (proxy + FlatOut UC splitscreen patch) without a Windows toolchain: gcc -m32 / as / ld + a small PE writer.
Needs only python3, gcc -m32, as, ld, objcopy, nm. No exe files."""
import os, struct, subprocess, sys
HERE = os.path.dirname(os.path.abspath(__file__))
SRC = os.path.join(HERE, "src"); OUT = os.path.join(HERE, "out"); os.makedirs(OUT, exist_ok=True)
# bytes of the original Fouc.exe (old) and of the patched code (new); no exe file is needed to build
PLAIN_DATA = {
    0x41AF71: (bytes.fromhex('80bec600000000756d'), bytes.fromhex('83be0c0b0000ff746d')),
    0x4B021A: (bytes.fromhex('02'), bytes.fromhex('01')),
    0x4B1D37: (bytes.fromhex('02'), bytes.fromhex('01')),
    0x41ADA4: (bytes.fromhex('0f848b000000'), bytes.fromhex('909090909090')),
    0x41FDBE: (bytes.fromhex('68a0000000'), bytes.fromhex('6800020000')),
    0x41FDE7: (bytes.fromhex('68a0000000'), bytes.fromhex('6800020000')),
}
HOOK_OLD = {
    0x5AA9A7: bytes.fromhex('33f6395d04'),
    0x4697B0: bytes.fromhex('8b4134740c'),
    0x48AC00: bytes.fromhex('e89b960600'),
    0x469295: bytes.fromhex('68000a0000'),
    0x4692D6: bytes.fromhex('8946248bc3'),
    0x46931E: bytes.fromhex('8bd1897924'),
    0x4DEF96: bytes.fromhex('e8d5d00000'),
    0x4EC19D: bytes.fromhex('e81e060000'),
    0x4682C3: bytes.fromhex('e8c80f0000'),
    0x469459: bytes.fromhex('e812e3ffff'),
    0x48ACFA: bytes.fromhex('e8e15affff'),
    0x41AE60: bytes.fromhex('5153568bf0'),
    0x480707: bytes.fromhex('e8e497f9ff'),
    0x46C010: bytes.fromhex('83b9b004000009'),
    0x465B5C: bytes.fromhex('39bcb354280000'),
    0x4697F3: bytes.fromhex('89be84020000'),
    0x4CA6E9: bytes.fromhex('53b84c896e00'),
    0x4F4325: bytes.fromhex('83e8027502dcc0'),
    0x489873: bytes.fromhex('e888550500'),
    0x5DBFC0: bytes.fromhex('8b44240481ec5c030000'),
    0x5DC04F: bytes.fromhex('6880c15d00'),
    0x4DEF2E: bytes.fromhex('8b0dc08f2909'),
    0x4DEF56: bytes.fromhex('e8d5880000'),
    0x4B16F7: bytes.fromhex('e8f4060000'),
    0x4E8279: bytes.fromhex('e8f219ffff'),
    0x4E7E12: bytes.fromhex('8bbfc4020000'),
    0x4DEECA: bytes.fromhex('0f94c283f805'),
    0x4E3F7B: bytes.fromhex('0f94c15556'),
    0x4E0924: bytes.fromhex('837c2474000f8594000000'),
    0x4E09BA: bytes.fromhex('e881050100'),
    0x4E6EA0: bytes.fromhex('81ec8c000000'),
    0x5AAB26: bytes.fromhex('8b432c85c0'),
    0x4696BC: bytes.fromhex('898ba40200008983a8020000'),
    0x4EE080: bytes.fromhex('83ec2081f900020000'),
    0x489768: bytes.fromhex('8d4ccb40d9542428'),
    0x41AD06: bytes.fromhex('bfa8c96d00'),
    # v61: frag derby with network rules (cmp dword [reg+0x4B0],5)
    0x48F117: bytes.fromhex('83bab004000005'),
    0x48F245: bytes.fromhex('83b8b004000005'),
    0x48F41C: bytes.fromhex('83bab004000005'),
    0x4904D4: bytes.fromhex('83b8b004000005'),
    0x490B75: bytes.fromhex('83b8b004000005'),
    0x490C29: bytes.fromhex('83b9b004000005'),
    0x4BA5C4: bytes.fromhex('83b8b004000005'),
    0x4DC194: bytes.fromhex('83b9b004000005'),
}
def orig(va, n):
    if va in PLAIN_DATA: return PLAIN_DATA[va][0]
    return HOOK_OLD[va]
def new(va, n): return PLAIN_DATA[va][1]

# --- patch table -----------------------------------------------------------------------------------------------
PLAIN = [(0x41AF71, 9), (0x4B021A, 1), (0x4B1D37, 1)]          # byte patches (old -> new)
EXTRA = [(0x41ADA4, "0f848b000000", "909090909090"),   # constructor: create engine-bay voices for every human car
         # FMOD System::init(maxchannels): 160 -> 512 (and the retry call). With 2 players + bots the 160 channels ran out and FMOD
         # reused channels of player 2's engine voices for other sounds; with 512 the extra channels are virtual (real voices stay 160)
         (0x41FDBE, "68a0000000", "6800020000"), (0x41FDE7, "68a0000000", "6800020000")]
HOOKS = [  # va, length replaced, opcode, payload symbol
    (0x5AA9A7, 5, 0xE9, "s_xin_a"),
    (0x4697B0, 5, 0xE9, "s_dev_b"),
    (0x48AC00, 5, 0xE8, "s_rf"),
    (0x469295, 5, 0xE9, "s_car_save"),
    (0x4692D6, 5, 0xE9, "s_car_restore0"),
    (0x46931E, 5, 0xE9, "s_car_restore"),
    (0x4DEF96, 5, 0xE8, "s_panel_draw"),
    (0x4EC19D, 5, 0xE8, "s_pos_fix"),
    (0x4682C3, 5, 0xE8, "s_bots_a"),
    (0x469459, 5, 0xE8, "s_bots_b"),
    (0x48ACFA, 5, 0xE8, "s_audio"),
    (0x41AE60, 5, 0xE9, "s_snd"),
    (0x480707, 5, 0xE8, "s_reverb"),
    (0x46C010, 7, 0xE9, "s_join"),
    (0x465B5C, 7, 0xE9, "s_chk"),
    (0x4697F3, 6, 0xE9, "s_cre"),
    (0x4CA6E9, 6, 0xE9, "s_reg"),
    (0x4F4325, 7, 0xE8, "s_aspect"),
    (0x489873, 5, 0xE8, "s_hud"),
    (0x5DBFC0, 10, 0xE9, "s_loadfile"),
    (0x5DC04F, 5, 0x68, "ss_reader"),
    (0x4DEF2E, 6, 0xE9, "s_dicam"),
    (0x4DEF56, 5, 0xE8, "s_dicall"),
    (0x4B16F7, 5, 0xE8, "s_fincall"),   # v30e: FINISH logo of player 2 on his own monitor    # v30c: indicators scaled to the half
    (0x4E8279, 5, 0xE8, "s_didraw"),    # v30c: indicators outside the half skipped     # v30: damage indicators: camera of this player's view
    (0x4E7E12, 6, 0xE8, "s_dimap"),     # v30: damage indicators: into this player's rectangle
    (0x4DEECA, 6, 0xE8, "s_ssf1"),      # v30: multiscreen: normal HUD
    (0x4E3F7B, 5, 0xE9, "s_ssf2"),
    (0x4E0924, 11, 0xE9, "s_map"),      # v30: minimap in split derby (SplitMap)
    (0x4E09BA, 5, 0xE8, "s_mapcall"),
    (0x4E6EA0, 6, 0xE9, "s_dbar"),      # DIAG only: damage bar log
    (0x5AAB26, 5, 0xE9, "s_poll"),      # v40: poll the hidden pads of XInput users 2 and 3 with the input manager
    (0x4696BC, 12, 0xE9, "s_drv"),      # v43: driver (character) of players 3 and 4
    (0x4EE080, 9, 0xE9, "s_hpart"),     # v51: HUD particles (nitro flames) into the right quarter / view
    (0x41AD06, 5, 0xE9, "s_eng"),       # v56: own FMOD channel group for the engine of every human car
    (0x489768, 8, 0xE9, "s_fade"),      # v52: reset flash only in the player's own quarter / view
    # v61: frag derby in split screen with the rules of the network game (FragDerbyOnline)
    (0x48F117, 7, 0xE9, "s_fn1"),
    (0x48F245, 7, 0xE9, "s_fn2"),
    (0x48F41C, 7, 0xE9, "s_fn3"),
    (0x4904D4, 7, 0xE9, "s_fn4"),
    (0x490B75, 7, 0xE9, "s_fn5"),
    (0x490C29, 7, 0xE9, "s_fn6"),
    (0x4BA5C4, 7, 0xE9, "s_fn7"),
    (0x4DC194, 7, 0xE9, "s_fn8"),
]
# sanity: what the original must contain at the hook sites (verified here, the DLL verifies it again at run time)
EXPECT = {0x5AA9A7: "33f6395d04", 0x4697B0: "8b4134740c", 0x48AC00: "e89b960600", 0x469295: "68000a0000",
          0x4692D6: "8946248bc3", 0x46931E: "8bd1897924", 0x4DEF96: "e8d5d00000", 0x4EC19D: "e81e060000",
          0x4682C3: "e8c80f0000", 0x469459: "e812e3ffff", 0x48ACFA: "e8e15affff", 0x41AE60: "5153568bf0", 0x480707: "e8e497f9ff",
          0x46C010: "83b9b004000009", 0x465B5C: "39bcb354280000", 0x4697F3: "89be84020000", 0x4CA6E9: "53b84c896e00", 0x4F4325: "83e8027502dcc0", 0x489873: "e888550500", 0x5DBFC0: "8b44240481ec5c030000", 0x5DC04F: "6880c15d00", 0x4DEF2E: "8b0dc08f2909", 0x4DEF56: "e8d5880000", 0x4B16F7: "e8f4060000", 0x4E8279: "e8f219ffff", 0x4E7E12: "8bbfc4020000", 0x4DEECA: "0f94c283f805", 0x4E3F7B: "0f94c15556", 0x4E0924: "837c2474000f8594000000", 0x4E09BA: "e881050100", 0x4E6EA0: "81ec8c000000", 0x5AAB26: "8b432c85c0", 0x4696BC: "898ba40200008983a8020000", 0x4EE080: "83ec2081f900020000", 0x489768: "8d4ccb40d9542428", 0x41AD06: "bfa8c96d00", 0x48F117: "83bab004000005", 0x48F245: "83b8b004000005", 0x48F41C: "83bab004000005", 0x4904D4: "83b8b004000005", 0x490B75: "83b8b004000005", 0x490C29: "83b9b004000005", 0x4BA5C4: "83b8b004000005", 0x4DC194: "83b9b004000005"}
NAMEDIAG = os.environ.get("NAMEDIAG") == "1"   # NAMEDIAG=1: write namelog.txt (player-name diagnostics in split screen); default off
DIAG = os.environ.get("DIAG") == "1"   # DIAG=1: diagnostics (splitlog.txt, hot keys, FMOD call counters, s_snd hook); default off
if not DIAG: HOOKS = [h for h in HOOKS if h[3] not in ("s_snd", "s_dbar")]
for va, n, op, sym in HOOKS: assert orig(va, n).hex() == EXPECT[va], hex(va)
D3D9_EXPORTS = sorted(["D3DPERF_BeginEvent", "D3DPERF_EndEvent", "D3DPERF_GetStatus", "D3DPERF_QueryRepeatFrame",
    "D3DPERF_SetMarker", "D3DPERF_SetOptions", "D3DPERF_SetRegion", "DebugSetLevel", "DebugSetMutex",
    "Direct3D9EnableMaximizedWindowedModeShim", "Direct3DCreate9", "Direct3DCreate9Ex",
    "Direct3DShaderValidatorCreate9", "PSGPError", "PSGPSampleTexture"])
assert len(D3D9_EXPORTS) == 15
IMPORTS = {"kernel32.dll": ["VirtualProtect", "FlushInstructionCache", "GetCurrentProcess", "GetSystemDirectoryA",
                            "LoadLibraryA", "GetProcAddress", "CreateFileA", "WriteFile", "VirtualAlloc", "GetPrivateProfileIntA"], "user32.dll": ["MessageBoxA", "GetAsyncKeyState", "GetSystemMetrics", "CreateWindowExA", "ShowWindow", "DestroyWindow", "GetDC", "ReleaseDC", "EnumDisplayMonitors", "GetMonitorInfoA", "SetWindowPos", "SetWindowLongA", "GetForegroundWindow", "FillRect", "DrawTextA"], "gdi32.dll": ["StretchDIBits", "CreateSolidBrush", "SetBkMode", "SetTextColor", "CreateFontA", "SelectObject", "DeleteObject"]}

def cbytes(b): return "{" + ",".join("0x%02x" % x for x in b) + "}"
def gen_tables():
    L = ['typedef unsigned char u8; typedef unsigned int u32;',
         'typedef struct { u32 va, len; const u8 *old, *nw; u32 op; const void *target; } Patch;']
    for _, _, _, sym in HOOKS: L.append("extern char %s[];" % sym)
    ents = []
    for k, (va, n) in enumerate(PLAIN):
        L.append("static const u8 po%d[] = %s; static const u8 pn%d[] = %s;" % (k, cbytes(orig(va, n)), k, cbytes(new(va, n))))
        ents.append("{0x%X,%d,po%d,pn%d,0,0}" % (va, n, k, k))
    for k, (va, oh, nh) in enumerate(EXTRA):
        assert orig(va, len(oh)//2).hex() == oh, hex(va)
        L.append("static const u8 eo%d[] = %s; static const u8 en_%d[] = %s;" % (k, cbytes(bytes.fromhex(oh)), k, cbytes(bytes.fromhex(nh))))
        ents.append("{0x%X,%d,eo%d,en_%d,0,0}" % (va, len(oh)//2, k, k))
    for k, (va, n, op, sym) in enumerate(HOOKS):
        L.append("static const u8 ho%d[] = %s;" % (k, cbytes(orig(va, n))))
        ents.append("{0x%X,%d,ho%d,0,0x%X,%s}" % (va, n, k, op, sym))
    L.append("const Patch g_patches[] = {" + ",".join(ents) + "};")
    L.append("const u32 g_npatches = %d;" % len(ents))
    for i, n in enumerate(D3D9_EXPORTS): L.append('static const char en%d[] = "%s";' % (i, n))
    L.append("const char *const g_names[] = {" + ",".join("en%d" % i for i in range(len(D3D9_EXPORTS))) + "};")
    L.append("const u32 g_nexp = %d;" % len(D3D9_EXPORTS))
    open(os.path.join(OUT, "tables.c"), "w").write("\n".join(L) + "\n")

def run(*a):
    r = subprocess.run(a, capture_output=True, text=True)
    if r.returncode: sys.exit("FAILED: %s\n%s%s" % (" ".join(a), r.stdout, r.stderr))
    return r.stdout

def build_objs():
    cf = ["-m32", "-O2", "-c", "-ffreestanding", "-fno-pic", "-fno-pie", "-fno-stack-protector", "-fno-asynchronous-unwind-tables",
          "-mno-sse", "-fno-builtin", "-fno-tree-loop-distribute-patterns", "-Wall", "-Wno-unused-function"] + (["-DDIAG"] if DIAG else []) + (["-DNAMEDIAG"] if NAMEDIAG else [])
    run("gcc", *cf, os.path.join(SRC, "loader.c"), "-o", os.path.join(OUT, "loader.o"))
    run("gcc", *cf, os.path.join(OUT, "tables.c"), "-o", os.path.join(OUT, "tables.o"))
    run("gcc", *cf, os.path.join(SRC, "diag.c"), "-o", os.path.join(OUT, "diag.o"))
    run("as", "--32", *(["--defsym", "NAMEDIAG=1"] if NAMEDIAG else []), os.path.join(SRC, "payload.s"), "-o", os.path.join(OUT, "payload.o"))
    run("as", "--32", os.path.join(SRC, "thunks.s"), "-o", os.path.join(OUT, "thunks.o"))

OBJS = ["payload.o", "thunks.o", "loader.o", "tables.o", "diag.o"]
def link(base, iat):
    """iat: dict name -> RVA of its IAT slot (dummy on the first pass). Returns (flat image bytes, symbol table)."""
    ld = os.path.join(OUT, "link_%x.ld" % base)
    open(ld, "w").write("ENTRY(DllMain)\nSECTIONS {\n . = 0x%x;\n .img : { *(.text .text.*) *(.rodata .rodata.*) *(.data .data.*) *(.bss .bss.*) *(COMMON) }\n"
                        " /DISCARD/ : { *(.comment) *(.note*) *(.eh_frame) *(.gnu*) }\n}\n" % (base + 0x1000))
    elf = os.path.join(OUT, "dll_%x.elf" % base)
    defs = ["--defsym=iat_%s=0x%x" % (n, base + r) for n, r in iat.items()]
    run("ld", "-m", "elf_i386", "-T", ld, *defs, "-o", elf, *[os.path.join(OUT, o) for o in OBJS])
    binf = elf + ".bin"
    run("objcopy", "-O", "binary", "-j", ".img", elf, binf)
    syms = {}
    for line in run("nm", elf).splitlines():
        p = line.split()
        if len(p) == 3: syms[p[2]] = int(p[0], 16) - base
    return open(binf, "rb").read(), syms

def align(x, a): return (x + a - 1) // a * a

def build_idata(rva):
    """returns (bytes, iat slot RVAs by name, dir rva/size of import table, iat rva/size)"""
    dlls = list(IMPORTS.items())
    nd = len(dlls)
    off = (nd + 1) * 20
    arrays = {}      # per-dll ILT offset, IAT offset
    for dll, fns in dlls:
        arrays[dll] = [off, off + (len(fns) + 1) * 4]; off += 2 * (len(fns) + 1) * 4
    names_off = {}; blob = bytearray()
    for dll, fns in dlls:
        for f in fns:
            names_off[f] = off + len(blob); blob += struct.pack("<H", 0) + f.encode() + b"\0"
            if len(blob) & 1: blob += b"\0"
        names_off[dll] = off + len(blob); blob += dll.encode() + b"\0"
    total = off + len(blob)
    buf = bytearray(total)
    buf[off:off + len(blob)] = blob
    slots = {}
    for k, (dll, fns) in enumerate(dlls):
        ilt, iat = arrays[dll]
        struct.pack_into("<IIIII", buf, k * 20, rva + ilt, 0, 0, rva + names_off[dll], rva + iat)
        for i, f in enumerate(fns):
            struct.pack_into("<I", buf, ilt + 4 * i, rva + names_off[f]); struct.pack_into("<I", buf, iat + 4 * i, rva + names_off[f])
            slots[f] = rva + iat + 4 * i
    iat_lo = min(a[1] for a in arrays.values()); iat_hi = max(a[1] + (len(IMPORTS[d]) + 1) * 4 for d, a in arrays.items())
    return bytes(buf), slots, (rva, (nd + 1) * 20), (rva + iat_lo, iat_hi - iat_lo)

def build_edata(rva, syms, dllname):
    n = len(D3D9_EXPORTS)
    hdr = 40; funcs = hdr; names = funcs + 4 * n; ords = names + 4 * n; strs = ords + 2 * n
    s = bytearray(); name_off = []
    dn = strs + len(s); s += dllname.encode() + b"\0"
    for nm in D3D9_EXPORTS: name_off.append(strs + len(s)); s += nm.encode() + b"\0"
    buf = bytearray(strs + len(s))
    struct.pack_into("<IIHHIIIIIII", buf, 0, 0, 0, 0, 0, rva + dn, 1, n, n, rva + funcs, rva + names, rva + ords)
    for i in range(n):
        struct.pack_into("<I", buf, funcs + 4 * i, syms["exp_%d" % i]); struct.pack_into("<I", buf, names + 4 * i, rva + name_off[i])
        struct.pack_into("<H", buf, ords + 2 * i, i)
    buf[strs:] = s
    return bytes(buf)

def make_relocs(b1, b2, d):
    assert len(b1) == len(b2)
    sites = []; j = 0
    while j < len(b1):
        if b1[j] != b2[j]:
            s = j - 3          # the two bases differ only in the top byte, so the first differing byte is the 4th byte of the field
            v = (struct.unpack_from("<I", b2, s)[0] - struct.unpack_from("<I", b1, s)[0]) & 0xFFFFFFFF if s >= 0 else 0
            if v != d: sys.exit("non-relocatable difference at image offset 0x%x (delta 0x%x)" % (j, v))
            sites.append(s); j = s + 4
        else: j += 1
    return sites

def reloc_block(sites):
    out = bytearray(); pages = {}
    for s in sites: pages.setdefault((0x1000 + s) & ~0xFFF, []).append((0x1000 + s) & 0xFFF)
    for pg in sorted(pages):
        e = [(3 << 12) | o for o in pages[pg]]
        if len(e) & 1: e.append(0)
        out += struct.pack("<II", pg, 8 + 2 * len(e)) + b"".join(struct.pack("<H", x) for x in e)
    return bytes(out)

def main():
    name = sys.argv[1] if len(sys.argv) > 1 else "d3d9.dll"
    gen_tables(); build_objs()
    dummy = {n: 0 for fns in IMPORTS.values() for n in fns}
    img, _ = link(0x10000000, dummy)
    text_rva = 0x1000; text_vs = align(len(img), 0x1000)
    idata_rva = text_rva + text_vs
    idata, slots, impdir, iatdir = build_idata(idata_rva)
    edata_rva = idata_rva + align(len(idata), 0x1000)
    B1, B2 = 0x10000000, 0x20000000
    b1, syms = link(B1, slots); b2, _ = link(B2, slots)
    assert len(b1) == len(img)
    sites = make_relocs(b1, b2, B2 - B1)
    edata = build_edata(edata_rva, syms, name)
    reloc_rva = edata_rva + align(len(edata), 0x1000)
    reloc = reloc_block(sites)
    soi = reloc_rva + align(len(reloc), 0x1000)
    secs = [(".text", text_rva, b1, 0xE0000060), (".idata", idata_rva, idata, 0xC0000040),
            (".edata", edata_rva, edata, 0x40000040), (".reloc", reloc_rva, reloc, 0x42000040)]
    hdr_size = 0x400; raw = hdr_size; table = []
    for nm, rva, data, ch in secs:
        rs = align(len(data), 0x200); table.append((nm, rva, len(data), raw, rs, ch)); raw += rs
    pe = bytearray(raw)
    pe[0:2] = b"MZ"; struct.pack_into("<I", pe, 0x3C, 0x80)
    pe[0x80:0x84] = b"PE\0\0"
    optsz = 0xE0
    struct.pack_into("<HHIIIHH", pe, 0x84, 0x14C, len(secs), 0, 0, 0, optsz, 0x2102)
    o = 0x98
    struct.pack_into("<HBBIIIIII", pe, o, 0x10B, 6, 0, align(len(b1), 0x200), 0, 0, syms["DllMain"], text_rva, edata_rva)
    struct.pack_into("<IIIHHHHHHIIIIHHIIIII", pe, o + 28, B1, 0x1000, 0x200, 4, 0, 0, 0, 4, 0, 0, soi, hdr_size, 0, 2, 0,
                     0x100000, 0x1000, 0x100000, 0x1000, 0)
    struct.pack_into("<I", pe, o + 92, 16)
    dd = o + 96
    struct.pack_into("<II", pe, dd + 0 * 8, edata_rva, len(edata))
    struct.pack_into("<II", pe, dd + 1 * 8, impdir[0], impdir[1])
    struct.pack_into("<II", pe, dd + 5 * 8, reloc_rva, len(reloc))
    struct.pack_into("<II", pe, dd + 12 * 8, iatdir[0], iatdir[1])
    sh = o + optsz
    for k, (nm, rva, vs, rp, rs, ch) in enumerate(table):
        pe[sh + 40 * k: sh + 40 * k + 8] = nm.encode().ljust(8, b"\0")
        struct.pack_into("<IIIIIIHHI", pe, sh + 40 * k + 8, vs, rva, rs, rp, 0, 0, 0, 0, ch)
    for (nm, rva, data, ch), (_, _, vs, rp, rs, _) in zip(secs, table): pe[rp:rp + len(data)] = data
    open(os.path.join(OUT, name), "wb").write(pe)
    print("built", name, len(pe), "bytes;", len(sites), "relocations; image", hex(len(b1)), "DllMain rva", hex(syms["DllMain"]))
    import json
    json.dump({"syms": syms, "text_rva": text_rva}, open(os.path.join(OUT, "syms.json"), "w"))
main()
