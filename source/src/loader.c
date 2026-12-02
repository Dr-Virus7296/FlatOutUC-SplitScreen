/* FlatOut: Ultimate Carnage splitscreen patch, DLL form.
 * Built as a proxy for the system d3d9.dll (put next to Fouc.exe). On load it checks that every byte it is going to
 * change is what the original Fouc.exe has, then writes the hooks into the game's memory; the exe file is not modified.
 * Freestanding code: no C runtime.
 */
typedef unsigned char u8;
typedef unsigned int u32;
#define STD __attribute__((stdcall))

extern STD int VirtualProtect(void *, u32, u32, u32 *);
extern STD int FlushInstructionCache(void *, const void *, u32);
extern STD void *GetCurrentProcess(void);
extern STD u32 GetSystemDirectoryA(char *, u32);
extern STD void *LoadLibraryA(const char *);
extern STD void *GetProcAddress(void *, const char *);
extern STD int MessageBoxA(void *, const char *, const char *, u32);

typedef struct {
    u32 va;            /* address in the game */
    u32 len;           /* number of bytes replaced */
    const u8 *old;     /* bytes the original exe must have there */
    const u8 *nw;      /* new bytes (plain patch), or 0 for a hook */
    u32 op;            /* hook: 0xE8 (call) or 0xE9 (jmp) to target */
    const void *target;
} Patch;

extern const Patch g_patches[];
extern const u32 g_npatches;
extern const char *const g_names[];     /* exports of the real d3d9.dll */
extern const u32 g_nexp;
void *g_real[16];

void *memcpy(void *d, const void *s, u32 n) { u8 *a = d; const u8 *b = s; while (n--) *a++ = *b++; return d; }
void *memset(void *d, int c, u32 n) { u8 *a = d; while (n--) *a++ = (u8)c; return d; }

static void put_hex(char *p, u32 v) {
    int i;
    for (i = 7; i >= 0; i--) { p[i] = "0123456789ABCDEF"[v & 15]; v >>= 4; }
}

static void init_proxy(void) {
    char path[300];
    u32 n = GetSystemDirectoryA(path, 260);
    static const char tail[] = "\\d3d9.dll";
    u32 i;
    void *h;
    if (n == 0 || n > 260) return;
    for (i = 0; i < sizeof(tail); i++) path[n + i] = tail[i];
    h = LoadLibraryA(path);
    if (!h) return;
    for (i = 0; i < g_nexp; i++) g_real[i] = GetProcAddress(h, g_names[i]);
}

static void apply_patches(void) {
    u32 i, j;
    /* 1. verify everything first; touch nothing if the exe is not the expected one */
    for (i = 0; i < g_npatches; i++) {
        const Patch *p = &g_patches[i];
        const u8 *m = (const u8 *)p->va;
        for (j = 0; j < p->len; j++) {
            if (m[j] != p->old[j]) {
                char msg[] = "Fouc.exe differs from the expected original at 0x00000000 (offset +0).\n"
                             "The splitscreen patch was NOT applied.\n"
                             "Use the original, unpatched Fouc.exe with this d3d9.dll.";
                put_hex(msg + 49, p->va);
                msg[67] = (char)('0' + (j % 10));
                MessageBoxA(0, msg, "FlatOut UC splitscreen", 0x10);
                return;
            }
        }
    }
    /* 2. apply */
    for (i = 0; i < g_npatches; i++) {
        const Patch *p = &g_patches[i];
        u8 *m = (u8 *)p->va;
        u32 oldprot = 0, tmp;
        u8 buf[128];
        if (p->len > sizeof(buf)) continue;
        if (p->nw) {
            for (j = 0; j < p->len; j++) buf[j] = p->nw[j];
        } else {
            u32 rel = (u32)p->target - (p->va + 5);
            if (p->op == 0x68) rel = (u32)p->target;                /* push imm32: the absolute address of our function */
            buf[0] = (u8)p->op;
            buf[1] = (u8)rel; buf[2] = (u8)(rel >> 8); buf[3] = (u8)(rel >> 16); buf[4] = (u8)(rel >> 24);
            for (j = 5; j < p->len; j++) buf[j] = 0x90;
        }
        if (!VirtualProtect(m, p->len, 0x40, &oldprot)) continue;
        for (j = 0; j < p->len; j++) m[j] = buf[j];
        VirtualProtect(m, p->len, oldprot, &tmp);
        FlushInstructionCache(GetCurrentProcess(), m, p->len);
    }
}

/* Splitscreen sound fix, part 1: three byte patches in the exe, switched on at race start only in splitscreen (game mode 9)
 * and switched off again in every other mode. Called from s_reverb (payload.s). */
typedef struct { u32 va; u32 len; u8 off[3]; u8 on[3]; } AudPatch;
static const AudPatch g_aud[] = {
    {0x421340, 3, {0x83, 0xEC, 0x10}, {0xB0, 0x01, 0xC3}},   /* "is the sound in range of a listener" -> always true (game has 1 listener) */
    {0x4249B9, 1, {0x74, 0, 0},       {0xEB, 0, 0}},         /* do not halve engine rpm for a car in another reverb zone */
    {0x4249C4, 1, {0x74, 0, 0},       {0xEB, 0, 0}},         /* do not zero engine rpm (flag 0x849A85 / [[0x9298FAC]+0x2760]) */
};
void audio_mode(u32 on) {
    u32 i, j;
    for (i = 0; i < sizeof(g_aud) / sizeof(g_aud[0]); i++) {
        const AudPatch *a = &g_aud[i];
        u8 *m = (u8 *)a->va; u32 op = 0, tmp;
        const u8 *src = on ? a->on : a->off;
        if (m[0] != a->off[0] && m[0] != a->on[0]) continue;     /* not the bytes we expect: leave it alone */
        if (!VirtualProtect(m, a->len, 0x40, &op)) continue;
        for (j = 0; j < a->len; j++) m[j] = src[j];
        VirtualProtect(m, a->len, op, &tmp);
        FlushInstructionCache(GetCurrentProcess(), m, a->len);
    }
}

/* Crash log: on an access violation append the exception address, registers and the code addresses found on the stack to
 * fouc_crash.txt (next to Fouc.exe). Does not handle the exception (the game crashes as before). */
u32 g_trace[12];       /* last steps of the sound hooks, filled by payload.s/diag.c */
static int g_nlog;
static char g_cb[4096]; static u32 g_cl;
static void cp(const char *s) { while (*s && g_cl < sizeof(g_cb) - 1) g_cb[g_cl++] = *s++; }
static void cx(u32 v) { int i; cp("0x"); for (i = 7; i >= 0; i--) { if (g_cl < sizeof(g_cb) - 1) g_cb[g_cl++] = "0123456789abcdef"[(v >> (i * 4)) & 15]; } }
static STD int crash_handler(u32 *ep) {
    u32 *rec = (u32 *)ep[0]; u8 *c = (u8 *)ep[1]; u32 i, n = 0, w;
    void *f;
    if (rec[0] != 0xC0000005 || g_nlog >= 4) return 0;
    g_nlog++; g_cl = 0;
    cp("=== AV at "); cx(rec[3]); cp(" access="); cx(rec[5]); cp(" addr="); cx(rec[6]); cp("\n");
    cp("eip "); cx(*(u32 *)(c + 0xB8)); cp(" eax "); cx(*(u32 *)(c + 0xB0)); cp(" ebx "); cx(*(u32 *)(c + 0xA4)); cp(" ecx "); cx(*(u32 *)(c + 0xAC));
    cp("\nedx "); cx(*(u32 *)(c + 0xA8)); cp(" esi "); cx(*(u32 *)(c + 0xA0)); cp(" edi "); cx(*(u32 *)(c + 0x9C)); cp(" ebp "); cx(*(u32 *)(c + 0xB4)); cp(" esp "); cx(*(u32 *)(c + 0xC4));
    cp("\ntrace"); for (i = 0; i < 12; i++) { cp(" "); cx(g_trace[i]); }
    cp("\nstack code addrs:");
    { u32 *sp = (u32 *)*(u32 *)(c + 0xC4);
      for (i = 0; i < 512 && n < 24; i++) { u32 v = sp[i]; if ((v >= 0x401000 && v < 0x70A000) || (v >= 0x10000000 && v < 0x10020000)) { cp(" "); cx(v); n++; } } }
    cp("\nraw stack (esp-0x30 ..):");
    { u32 *sp = (u32 *)(*(u32 *)(c + 0xC4) - 0x30);
      for (i = 0; i < 40; i++) { if (i % 8 == 0) cp("\n "); cp(" "); cx(sp[i]); } }
    cp("\n");
    f = CreateFileA("fouc_crash.txt", 0x40000000, 1, 0, 4, 0x80, 0);
    if ((u32)f != 0xFFFFFFFF) { SetFilePointer(f, 0, 0, 2); WriteFile(f, g_cb, g_cl, &w, 0); CloseHandle(f); }
    return 0;
}

void ms_log(const char *t, int v);
void ms_restore(void);
STD int DllMain(void *inst, u32 reason, void *reserved) {
    (void)inst; (void)reserved;
    if (reason == 1) {
        init_proxy();
        apply_patches();
        ms_log("d3d9.dll v63 loaded, patches applied", 24);
    } else if (reason == 0) ms_restore();
    return 1;
}
