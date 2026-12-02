/* Splitscreen DLL: D3D9 device hook (viewport fix) and sound listener fix, plus optional diagnostics.
 * Diagnostics (splitlog.txt, hot keys F6/F8/F9/F10/F11, FMOD call counters) are compiled in only with -DIAG: build with DIAG=1. Off by default. */
typedef unsigned char u8; typedef unsigned short u16; typedef unsigned int u32;
#define STD __attribute__((stdcall))
extern STD void *CreateFileA(const char *, u32, u32, void *, u32, u32, void *);
extern STD int WriteFile(void *, const void *, u32, u32 *, void *);
extern STD void *VirtualAlloc(void *, u32, u32, u32);
extern STD short GetAsyncKeyState(int);
extern void *g_real[16];
void *memcpy(void *, const void *, u32);
void *memset(void *, int, u32);

static void *g_file; static int g_cap, g_req, g_frames, g_ncap, g_lines, g_pendkey, g_started;
static char g_buf[16384]; static u32 g_len;
typedef STD int (*fn)();
static u32 *g_dev_orig;             /* original device vtable */
static u32 g_d3d_orig_create;
/* ---- viewport fix ---- */
static int g_fix = 1, g_pass;                 /* g_pass: 0 = not in a scene pass, 1/2 = splitscreen pass */
static u32 g_prx, g_pry, g_prw, g_prh;        /* viewport rect of the current pass (layout entry 0) */
static u32 g_dev, g_bbw, g_bbh, g_bbfmt, g_rt_bb;    /* back buffer description, "current render target is the back buffer" */


static void flush(void) { u32 w; if (g_file && g_len) WriteFile(g_file, g_buf, g_len, &w, 0); g_len = 0; }
static u32 g_lc, g_lcams[2]; static int g_afix = 1;
static void putc_(char c) { if (g_len >= sizeof(g_buf)) flush(); g_buf[g_len++] = c; }
static void puts_(const char *s) { while (*s) putc_(*s++); }
static void putd(int v) { char t[12]; int n = 0; if (v < 0) { putc_('-'); v = -v; } if (!v) putc_('0'); while (v) { t[n++] = '0' + v % 10; v /= 10; } while (n) putc_(t[--n]); }
static void putx(u32 v) { int i; puts_("0x"); for (i = 7; i >= 0; i--) putc_("0123456789abcdef"[(v >> (i * 4)) & 15]); }
static void putf(u32 bits) {
    union { u32 u; float f; } c; c.u = bits;
    float f = c.f; int neg = 0;
    if (bits == 0) { puts_("0"); return; }
    if (!(f == f) || f > 1e9f || f < -1e9f) { putx(bits); return; }
    if (f < 0) { neg = 1; f = -f; }
    if (neg) putc_('-');
    u32 ip = (u32)f; float fr = f - (float)ip; u32 frac = (u32)(fr * 10000.0f + 0.5f);
    if (frac >= 10000) { ip++; frac -= 10000; }
    putd((int)ip); putc_('.');
    putc_('0' + frac / 1000); putc_('0' + frac / 100 % 10); putc_('0' + frac / 10 % 10); putc_('0' + frac % 10);
}
static int g_snd; static int g_numl_state = 1;
static void nl(void) { putc_('\n'); g_lines++; }
#define ON (g_cap && g_lines < 60000)

/* resource table: pointer -> w,h,usage,fmt (only render targets and big textures) */
typedef struct { u32 p, w, h, usage, fmt; } Res;
static Res g_res[1024]; static int g_nres;
static void res_add(u32 p, u32 w, u32 h, u32 usage, u32 fmt) { if (p && g_nres < 1024) { Res *r = &g_res[g_nres++]; r->p = p; r->w = w; r->h = h; r->usage = usage; r->fmt = fmt; } }
static Res *res_find(u32 p) { int i; for (i = 0; i < g_nres; i++) if (g_res[i].p == p) return &g_res[i]; return 0; }
static u32 g_sh[512]; static int g_nsh;
static int shid(u32 p) { int i; for (i = 0; i < g_nsh; i++) if (g_sh[i] == p) return i; if (g_nsh < 512) g_sh[g_nsh++] = p; return g_nsh - 1; }

static void surf(u32 s) {
    u32 d[16];
    if (!s) { puts_("null"); return; }
    d[6] = d[7] = 0;
    ((STD int (*)(u32, u32 *))(*(u32 **)s)[12])(s, d);
    puts_("S"); putx(s); puts_("("); putd(d[6]); puts_("x"); putd(d[7]); puts_(" fmt"); putd(d[0]); puts_(" u"); putx(d[2]); puts_(")");
}
static void rect(const u32 *r) { if (!r) { puts_("full"); return; } puts_("["); putd(r[0]); puts_(","); putd(r[1]); puts_(" - "); putd(r[2]); puts_(","); putd(r[3]); puts_("]"); }

/* draw aggregation */
static int g_dn; static u32 g_dtype, g_dprim;
static void draws_flush(void) { if (g_dn && ON) { puts_("  draw x"); putd(g_dn); puts_(" last type="); putd(g_dtype); puts_(" prim="); putd(g_dprim); nl(); } g_dn = 0; }

#define O(i) ((fn)g_dev_orig[i])
static void ms_present(void);
static int g_ms_skip;                   /* 1 = the real Present is skipped: monitor 1 keeps its last frame while player 2 chooses his car */
static void ms_idle(void);
extern volatile int g_ms_mode;
void ms_set(int v);
void ms_log(const char *t, int v);
static int g_lmode; static void cf_tick(void); static void q_idle_tick(void); static void lmode_key(void); static void dspbyp_key(void); static void dbg_keys_tick(void); static void q_compose(int inscene); static int g_q_act, g_q_done;
/* v63: g_q_hudless = the last race frame drew no player HUD (pause menu, results screen, ...), see diag_mark(3) */
static int g_q_hudless, g_q_early;
static STD int h_Present(u32 d, u32 a, u32 b, u32 c, u32 e) {
    int r;
    draws_flush();
    if (g_cap) { puts_("PRESENT"); nl(); flush(); g_cap = 0; g_ncap++; }
    else if (g_req) { g_cap = 1; g_req = 0; g_lines = 0; puts_("##### FRAME "); putd(g_frames); nl(); }
#ifdef DIAG   /* hot keys: only in the diagnostic build */
    if (GetAsyncKeyState(0x77) & 1) { if (!g_cap && g_ncap < 12) g_req = 1; }
    if (GetAsyncKeyState(0x75) & 1) { g_afix ^= 1; puts_(g_afix ? "AUDIO FIX ON" : "AUDIO FIX OFF"); nl(); flush(); }
    if (GetAsyncKeyState(0x7A) & 1) { puts_("##### FMOD SNAPSHOT"); nl(); fmod_snapshot(); flush(); }
    if (GetAsyncKeyState(0x79) & 1) { g_snd = 8; puts_("##### SOUND SNAPSHOT"); nl(); { u32 st = *(u32 *)0x9298FAC, lay = *(u32 *)0x715E68; puts_("mode "); putd(st ? *(u32 *)(st + 0x4B0) : -1); puts_(" layouts "); putd(lay ? *(u32 *)(lay + 0x3C) : -1); puts_(" sys "); putx(*(u32 *)0x7640FC); puts_(" numl "); putd(g_numl_state); nl(); { int k, j; puts_("audio count "); putd(g_lc); nl(); for (k = 0; k < 2; k++) { u32 c = g_lcams[k]; puts_("CAM"); putd(k); puts_(" "); putx(c); puts_(" pos "); if (c > 0x10000) { for (j = 0; j < 3; j++) { putf(*(u32 *)(c + 0x70 + j * 4)); puts_(" "); } puts_(" fwd "); for (j = 0; j < 3; j++) { putf(*(u32 *)(c + 0x60 + j * 4)); puts_(" "); } puts_(" up "); for (j = 0; j < 3; j++) { putf(*(u32 *)(c + 0x50 + j * 4)); puts_(" "); } } nl(); } } } flush(); }
    if (GetAsyncKeyState(0x78) & 1) { g_fix ^= 1; puts_(g_fix ? "FIX ON" : "FIX OFF"); nl(); }
#endif
    if (GetAsyncKeyState(0x7B) & 1) { ms_log("F12 pressed", 0); ms_set(g_ms_mode ^ 1); }
    dbg_keys_tick();
    cf_tick();
    if (g_q_act && !g_q_done) {
        /* v63: no player HUD in this frame (pause menu, results): the pictures are put together only now, on top of the menu that is
         * already drawn. From the next frame on they are put together right after the scene, before the menu (diag_mark(3)). */
        if (!g_q_hudless) { g_q_hudless = 1; ms_log("one screen 3-4 players: no HUD this frame (menu?), pictures put together before the menu from now on", 0); }
        q_compose(0);
    }
    q_idle_tick();
    ms_present();
    if (g_ms_skip) { ms_idle(); return 0; }
    r = ((STD int (*)(u32, u32, u32, u32, u32))g_dev_orig[17])(d, a, b, c, e);
    return r;
}
static STD int h_SetViewport(u32 d, const u32 *v0) {
    u32 vv[6]; const u32 *v = v0; int k;
    if (g_fix && g_pass) {
        for (k = 0; k < 6; k++) vv[k] = v0[k];
        if (g_rt_bb) {
            /* composite into the back buffer: only into this player's half */
            if (v0[0] == 0 && v0[1] == 0 && v0[2] == g_bbw && v0[3] == g_bbh) { vv[0] = g_prx; vv[1] = g_pry; vv[2] = g_prw; vv[3] = g_prh; v = vv; if (ON) { puts_("  (fix: composite viewport -> pass rect)"); nl(); } }
        } else if (v0[0] == g_prx && v0[1] == g_pry && v0[2] == g_prw && v0[3] == g_prh) {
            /* scene viewport: use the whole render target so that screen-space effects see a normal full screen */
            vv[0] = 0; vv[1] = 0; vv[2] = g_bbw; vv[3] = g_bbh; v = vv; if (ON) { puts_("  (fix: scene viewport -> full)"); nl(); }
        }
    }
    if (ON) { draws_flush(); puts_("VIEWPORT x="); putd(v[0]); puts_(" y="); putd(v[1]); puts_(" w="); putd(v[2]); puts_(" h="); putd(v[3]); puts_(" z="); putf(v[4]); puts_(".."); putf(v[5]); nl(); }
    return ((STD int (*)(u32, const u32 *))g_dev_orig[47])(d, v);
}
static u32 ms_rt_sub(u32 s);
static int is_bb(u32 s) {
    u32 d[16];
    if (!s) return 0;
    d[0] = d[6] = d[7] = 0;
    ((STD int (*)(u32, u32 *))(*(u32 **)s)[12])(s, d);
    return d[0] == g_bbfmt && d[6] == g_bbw && d[7] == g_bbh;
}
static STD int h_SetRenderTarget(u32 d, u32 i, u32 s) {
    if (ON) { draws_flush(); puts_("SETRT "); putd(i); puts_(" "); surf(s); nl(); }
    if (i == 0 && g_pass) g_rt_bb = is_bb(s);
    if (i == 0) s = ms_rt_sub(s);
    return ((STD int (*)(u32, u32, u32))g_dev_orig[37])(d, i, s);
}
static STD int h_SetDepthStencilSurface(u32 d, u32 s) {
    if (ON) { draws_flush(); puts_("SETDS "); surf(s); nl(); }
    return ((STD int (*)(u32, u32))g_dev_orig[39])(d, s);
}
static STD int h_Clear(u32 d, u32 n, const u32 *r, u32 fl, u32 col, u32 z, u32 st) {
    if (ON) { draws_flush(); puts_("CLEAR n="); putd(n); puts_(" flags="); putx(fl); puts_(" color="); putx(col); if (n && r) { puts_(" r0="); rect(r); } nl(); }
    return ((STD int (*)(u32, u32, const u32 *, u32, u32, u32, u32))g_dev_orig[43])(d, n, r, fl, col, z, st);
}
static STD int h_StretchRect(u32 d, u32 s, const u32 *sr, u32 t, const u32 *tr, u32 f) {
    if (ON) { draws_flush(); puts_("STRETCH "); surf(s); puts_(" "); rect(sr); puts_(" -> "); surf(t); puts_(" "); rect(tr); puts_(" f="); putd(f); nl(); }
    return ((STD int (*)(u32, u32, const u32 *, u32, const u32 *, u32))g_dev_orig[34])(d, s, sr, t, tr, f);
}
static STD int h_SetTexture(u32 d, u32 st, u32 t) {
    if (ON && t) { Res *r = res_find(t); if (r) { draws_flush(); puts_("  tex"); putd(st); puts_("="); putx(t); puts_(" "); putd(r->w); puts_("x"); putd(r->h); puts_(" u"); putx(r->usage); nl(); } }
    return ((STD int (*)(u32, u32, u32))g_dev_orig[65])(d, st, t);
}
static STD int h_SetScissorRect(u32 d, const u32 *r) {
    if (ON) { draws_flush(); puts_("SCISSOR "); rect(r); nl(); }
    return ((STD int (*)(u32, const u32 *))g_dev_orig[75])(d, r);
}
static STD int h_SetRenderState(u32 d, u32 s, u32 v) {
    if (ON && s == 174) { draws_flush(); puts_("RS scissortest="); putd(v); nl(); }
    return ((STD int (*)(u32, u32, u32))g_dev_orig[57])(d, s, v);
}
static STD int h_SetVertexShader(u32 d, u32 s) {
    if (ON) { draws_flush(); puts_("VS#"); putd(shid(s)); nl(); }
    return ((STD int (*)(u32, u32))g_dev_orig[92])(d, s);
}
static STD int h_SetPixelShader(u32 d, u32 s) {
    if (ON) { draws_flush(); puts_("PS#"); putd(shid(s)); nl(); }
    return ((STD int (*)(u32, u32))g_dev_orig[107])(d, s);
}
/* screen-size-like float values: 3840 2160 1080 1920 540 and reciprocals / ratios (compared on the top 16 bits) */
static const u32 k_scr[] = {0x45700000/*3840*/,0x45070000/*2160*/,0x44870000/*1080*/,0x44f00000/*1920*/,0x44070000/*540*/,0x44700000/*960*/,0x39888889/*1/3840*/,0x39f2b9d6/*1/2160*/,0x3a72b9d6/*1/1080*/,0x3a088889/*1/1920*/,0x3972b9d6/*0.5/2160*/,0x39088889/*0.5/3840*/,0x3f100000/*.5625*/,0x3fe38e39/*16/9*/,0x40638e39/*32/9*/,0x3e900000/*.28125*/,0x3a72b9d6/*2/2160*/,0x3a088889/*2/3840*/,0x3af2b9d6/*1/540*/,0x3a888889/*1/960*/,0x3af2b9d6/*4/2160*/};
static int hit(u32 b) { int i; for (i = 0; i < (int)(sizeof(k_scr) / 4); i++) if (((b ^ k_scr[i]) & 0xFFFF0000u) == 0) return 1; return 0; }
static int g_nconst;
static void constlog(const char *nm, u32 reg, const u32 *v, u32 n) {
    u32 i, any = 0;
    if (!ON || g_nconst > 600) return;
    for (i = 0; i < n * 4; i++) if (hit(v[i])) any = 1;
    if (!any) return;
    g_nconst++; draws_flush(); puts_(nm); puts_(" c"); putd(reg); puts_(" n="); putd(n); puts_(":");
    for (i = 0; i < n * 4 && i < 16; i++) { puts_(" "); putf(v[i]); }
    nl();
}
static STD int h_SetVSF(u32 d, u32 r, const u32 *v, u32 n) { constlog("VSF", r, v, n); return ((STD int (*)(u32, u32, const u32 *, u32))g_dev_orig[94])(d, r, v, n); }
static STD int h_SetPSF(u32 d, u32 r, const u32 *v, u32 n) { constlog("PSF", r, v, n); return ((STD int (*)(u32, u32, const u32 *, u32))g_dev_orig[109])(d, r, v, n); }
static STD int h_DP(u32 d, u32 t, u32 s, u32 c) { if (ON) { g_dn++; g_dtype = t; g_dprim = c; } return ((STD int (*)(u32, u32, u32, u32))g_dev_orig[81])(d, t, s, c); }
static STD int h_DIP(u32 d, u32 t, int bv, u32 mi, u32 nv, u32 si, u32 pc) { if (ON) { g_dn++; g_dtype = t; g_dprim = pc; } return ((STD int (*)(u32, u32, int, u32, u32, u32, u32))g_dev_orig[82])(d, t, bv, mi, nv, si, pc); }
static STD int h_DPUP(u32 d, u32 t, u32 c, const void *p, u32 s) { if (ON) { g_dn++; g_dtype = t; g_dprim = c; } return ((STD int (*)(u32, u32, u32, const void *, u32))g_dev_orig[83])(d, t, c, p, s); }
static STD int h_DIPUP(u32 d, u32 t, u32 a, u32 b, u32 c, const void *e, u32 f, const void *g, u32 h) { if (ON) { g_dn++; g_dtype = t; g_dprim = c; } return ((STD int (*)(u32, u32, u32, u32, u32, const void *, u32, const void *, u32))g_dev_orig[84])(d, t, a, b, c, e, f, g, h); }

static STD int h_CreateTexture(u32 d, u32 w, u32 h, u32 lv, u32 us, u32 fmt, u32 pool, u32 *out, void *sh) {
    int r = ((STD int (*)(u32, u32, u32, u32, u32, u32, u32, u32 *, void *))g_dev_orig[23])(d, w, h, lv, us, fmt, pool, out, sh);
    if (r >= 0 && out && (w >= 256 || (us & 3))) { res_add(*out, w, h, us, fmt); puts_("CREATETEX "); putx(*out); puts_(" "); putd(w); puts_("x"); putd(h); puts_(" lv="); putd(lv); puts_(" usage="); putx(us); puts_(" fmt="); putd(fmt); nl(); }
    return r;
}
static STD int h_CreateRenderTarget(u32 d, u32 w, u32 h, u32 fmt, u32 ms, u32 mq, u32 lk, u32 *out, void *sh) {
    int r = ((STD int (*)(u32, u32, u32, u32, u32, u32, u32, u32 *, void *))g_dev_orig[28])(d, w, h, fmt, ms, mq, lk, out, sh);
    if (r >= 0 && out) { puts_("CREATERT "); putx(*out); puts_(" "); putd(w); puts_("x"); putd(h); puts_(" fmt="); putd(fmt); puts_(" ms="); putd(ms); nl(); }
    return r;
}
static STD int h_CreateDepth(u32 d, u32 w, u32 h, u32 fmt, u32 ms, u32 mq, u32 dc, u32 *out, void *sh) {
    int r = ((STD int (*)(u32, u32, u32, u32, u32, u32, u32, u32 *, void *))g_dev_orig[29])(d, w, h, fmt, ms, mq, dc, out, sh);
    if (r >= 0 && out) { puts_("CREATEDS "); putx(*out); puts_(" "); putd(w); puts_("x"); putd(h); puts_(" fmt="); putd(fmt); nl(); }
    return r;
}


/* ================================================================================================================
 * MULTISCREEN (two monitors): player 1 stays in the game window, player 2 is shown in a borderless window on the 2nd monitor.
 * Both players use a full-screen layout. After each scene pass and around each HUD panel the finished image of the player is
 * kept in its own render-target copy (g_ms_tex[0/1]); the image of player 2 is read back every frame and drawn with GDI into
 * the 2nd window. Works in exclusive full screen and in windowed mode. Needs a non-multisampled back buffer.
 * ================================================================================================================ */
extern STD int GetSystemMetrics(int);
extern STD int SetWindowPos(void *, void *, int, int, int, int, u32);
extern STD int SetWindowLongA(void *, int, int);
extern STD u32 GetPrivateProfileIntA(const char *, const char *, int, const char *);
extern STD void *CreateWindowExA(u32, const char *, const char *, u32, int, int, int, int, void *, void *, void *, void *);
extern STD int ShowWindow(void *, int);
extern STD int DestroyWindow(void *);
extern STD void *GetDC(void *);
extern STD int ReleaseDC(void *, void *);
extern STD int StretchDIBits(void *, int, int, int, int, int, int, int, int, const void *, const void *, u32, u32);
extern STD int EnumDisplayMonitors(void *, void *, void *, int);
extern STD int GetMonitorInfoA(void *, void *);
extern STD void *CreateSolidBrush(u32);
extern STD int FillRect(void *, const int *, void *);
extern STD int SetBkMode(void *, int);
extern STD u32 SetTextColor(void *, u32);
extern STD void *CreateFontA(int, int, int, int, int, u32, u32, u32, u32, u32, u32, u32, u32, const char *);
extern STD void *SelectObject(void *, void *);
extern STD int DeleteObject(void *);
extern STD int DrawTextA(void *, const char *, int, int *, u32);

volatile int g_ms_mode;                 /* set from Lua (Input.SetMultiScreen): 1 = player 2 on the 2nd monitor */
volatile int g_ms_status;               /* 0 = not tried / ok, 1 = multisampled back buffer, 2 = resources failed, 3 = no 2nd monitor, 4 = window failed */
volatile int g_ms_act;
volatile int g_ms_menu;                 /* 2nd monitor in menus: 0 = off, 1 = "player 2: choose car" panel (default after SetMultiScreen(1)), 2 = mirror of the menu (player 2 is choosing his car) */
static int g_ms_pm;                     /* the panel was already drawn */
static volatile int g_ms_p2user = -1;   /* XInput user index of player 2's pad (-1 = unknown / no pad), updated by ms_p2_press */
volatile int g_ms_lobby;                /* set only by Lua Input.SetMenuMirror(1): the multiscreen lobby is on screen, so the race path is never used */
static int g_ms_fseen;                  /* a scene pass (race frame) happened since the last Present */
static int g_ms_vis;          /* active in this frame, 2nd window visible */
static u32 g_ms_pid[4], g_ms_sys[2], g_ms_w, g_ms_h, g_ms_fmt, g_ms_cur, g_ms_have;
/* v62: one screen, 3 players: ThreeWide=1 (default) = player 1 gets the whole top half (wide, like split screen for two), players 2 and 3
 * the two bottom quarters; 0 = four quarters with the 4th black, as in v40-v61. g_q_w3 = this frame uses the wide layout. */
static int g_q_wide = -1, g_q_w3;
/* v62: rectangle (x, y, w, h in back buffer pixels) of view k on one screen with 3-4 players: quarters, or with the wide 3-player
 * layout view 0 = top half, view 1 = bottom left, view 2 = bottom right */
static void q_cell(int k, int *r) {
    int W = (int)g_ms_w, H = (int)g_ms_h, hw = W / 2, hh = H / 2;
    if (g_q_w3) {
        if (k <= 0) { r[0] = 0; r[1] = 0; r[2] = W; r[3] = hh; }
        else { r[0] = k == 1 ? 0 : hw; r[1] = hh; r[2] = k == 1 ? hw : W - hw; r[3] = H - hh; }
        return;
    }
    r[0] = (k & 1) * hw; r[1] = (k >> 1) * hh; r[2] = (k & 1) ? W - hw : hw; r[3] = (k >> 1) ? H - hh : hh;
}
/* v40: up to 4 players. g_np = players of the split screen race (Lua Input.SetPlayers), g_p3mon = monitor of player 3 in multiscreen (1/2),
 * player 4 is on the other monitor. Per view k (0..3 = P1..P4): g_ms_tgt[k] = where the view is drawn: 0 back buffer (monitor 1),
 * 1 g_ms_rt2 (monitor 2), 2..4 g_q_rt[0..2] (one screen, 3-4 players: own full-size target, later scaled into its quarter);
 * g_ms_half[k] 1 = the view is half of a monitor (split HUD, doubled aspect). */
volatile int g_np = 2, g_monmask = 2;   /* v46: g_monmask bit k = player k+1 is on monitor 2 (player 1 is always on monitor 1) */
static int g_ms_tgt[4], g_ms_half[4], g_ms_shud[4], g_q_shud = -1;   /* v50 g_ms_shud: split HUD for a quarter view */
/* g_q_act (this frame: one screen, 3-4 players in quarters) and g_q_done are declared before h_Present */
static u32 g_q_rt[3], g_q_tex, g_q_ts, g_q_sb; static int g_q_have, g_q_bits;
static u32 ms_tsurf(int t);
volatile int g_view;                    /* view of the scene pass that is being drawn (s_rf) */
volatile int g_ms_curhalf;              /* that view is a half of its monitor (s_aspect) */
static void *g_ms_hwnd; static int g_ms_mx, g_ms_my, g_ms_mw, g_ms_mh;
static u8 *g_ms_buf;
static void *g_ms_log;
static int g_windowed; static void *g_game_hwnd;
static void ms_fit_game_window(void);

void ms_log(const char *t, int v);
static void mslog(const char *t, int v) { ms_log(t, v); }
void ms_log(const char *t, int v) {
    char b[64]; int n = 0, i; u32 w;
    if (!g_ms_log) g_ms_log = CreateFileA("multiscreen.log", 0x40000000, 1, 0, 2, 0x80, 0);
    if (!g_ms_log || g_ms_log == (void *)-1) return;
    while (*t && n < 50) b[n++] = *t++;
    b[n++] = ' ';
    { char d[12]; int k = 0; u32 u = (u32)v; if (v < 0) { b[n++] = '-'; u = (u32)-v; } if (!u) d[k++] = '0'; while (u) { d[k++] = '0' + u % 10; u /= 10; } for (i = k - 1; i >= 0; i--) b[n++] = d[i]; }
    b[n++] = '\r'; b[n++] = '\n';
    WriteFile(g_ms_log, b, n, &w, 0);
}
int ms_monitors(void);
void ms_set(int v);
#define REL(s) ((STD u32 (*)(u32))(*(u32 **)(s))[2])(s)
static int g_ms_enumlog;
static STD int ms_enum(void *mon, void *dc, int *rc, int lp) {
    int mi[10]; (void)dc; (void)rc; (void)lp;
    mi[0] = 40;
    if (!GetMonitorInfoA(mon, mi)) return 1;
    if (g_ms_enumlog) { mslog("monitor flags(1=primary)", mi[9]); mslog("  left", mi[1]); mslog("  top", mi[2]); mslog("  width", mi[3] - mi[1]); mslog("  height", mi[4] - mi[2]); }
    if (!(mi[9] & 1) && !g_ms_mw) { g_ms_mx = mi[1]; g_ms_my = mi[2]; g_ms_mw = mi[3] - mi[1]; g_ms_mh = mi[4] - mi[2]; }
    return 1;
}
typedef STD int (*fnEDD)(const char *, u32, void *, u32);
typedef STD int (*fnSDC)(u32, void *, u32, void *, u32);
extern STD void *LoadLibraryA(const char *);
extern STD void *GetProcAddress(void *, const char *);
static int g_ms_ext;                    /* 1: we switched Windows from Duplicate to Extend and must switch back */
static void *u32dll(const char *fn) { static void *h; if (!h) h = LoadLibraryA("user32.dll"); return h ? GetProcAddress(h, fn) : 0; }
/* physical monitors that are active on the desktop, also those that only mirror another one (Duplicate mode) */
static int ms_phys(int logit) {
    fnEDD edd = (fnEDD)u32dll("EnumDisplayDevicesA"); u8 dd[424], mon[424]; int i, j, cnt = 0;
    if (!edd) return 0;
    for (i = 0; i < 16; i++) {
        memset(dd, 0, sizeof dd); *(u32 *)dd = 424;
        if (!edd(0, i, dd, 0)) break;
        if (logit) { mslog("display device", i); mslog("  flags", *(u32 *)(dd + 164)); }
        if (!(*(u32 *)(dd + 164) & 1)) continue;
        for (j = 0; j < 8; j++) {
            memset(mon, 0, sizeof mon); *(u32 *)mon = 424;
            if (!edd((const char *)(dd + 4), j, mon, 0)) break;
            if (logit) { mslog("  monitor", j); mslog("    flags", *(u32 *)(mon + 164)); }
            if (*(u32 *)(mon + 164) & 1) cnt++;
        }
    }
    return cnt;
}
int ms_monitors(void) {
    static int last = -1; int n = GetSystemMetrics(80), p = ms_phys(0), r = p > n ? p : n;
    if (n * 16 + p != last) {
        last = n * 16 + p; mslog("GetSystemMetrics(SM_CMONITORS) ->", n); mslog("active physical monitors ->", p); ms_phys(1);
        g_ms_enumlog = 1; g_ms_mw = 1; EnumDisplayMonitors(0, 0, (void *)ms_enum, 0); g_ms_mw = 0; g_ms_enumlog = 0;
    }
    return r;
}
static int sdc(u32 flags) { fnSDC f = (fnSDC)u32dll("SetDisplayConfig"); int r; if (!f) { mslog("SetDisplayConfig not available", 0); return -1; } r = f(0, 0, 0, 0, flags); mslog("SetDisplayConfig result", r); return r; }
void ms_restore(void) { if (g_ms_ext) { g_ms_ext = 0; sdc(0x80 | 0x2); } }       /* APPLY | TOPOLOGY_CLONE */
void ms_set(int v) {
    g_ms_mode = v; g_ms_menu = v ? 1 : 0; g_ms_lobby = 0; mslog("Lua SetMultiScreen", v);
    if (!v) { g_ms_act = 0; if (g_ms_vis && g_ms_hwnd) { ShowWindow(g_ms_hwnd, 0); g_ms_vis = 0; } }
    if (v && GetSystemMetrics(80) < 2 && ms_phys(0) >= 2) {
        mslog("Duplicate mode detected, switching Windows to Extend", 0);
        if (sdc(0x80 | 0x4) == 0) { g_ms_ext = 1; mslog("monitors now", GetSystemMetrics(80)); ms_fit_game_window(); }
    } else if (!v) ms_restore();
}
static u32 g_ms_rt2, g_ms_tex1, g_ms_tex2, g_ms_bbp, g_ms_n2, g_ms_rw, g_ms_rh, g_ms_sc;
/* Lua Input.SetMenuMirror(0/1): the menu is mirrored to the 2nd monitor (only in multiscreen mode). 0 hides the 2nd window again. */
void ms_menu_set(int v) {
    if (v >= 100) { mslog("Lua trace", v); return; }   /* 100+: trace points of the Lua scripts, no state change */
    /* 0 off, 1 "choose car" panel on monitor 2, 2 menu mirrored to monitor 2 (player 2 chooses his car),
     * v39: 3 player 3 chooses his car on monitor 1 (panel stays on monitor 2), 4 player 3 chooses his car on monitor 2 (mirror) */
    g_ms_menu = v < 0 ? 0 : v > 5 ? 5 : v; g_ms_lobby = g_ms_menu ? 1 : 0; g_ms_pm = 0; mslog("Lua SetMenuMirror", g_ms_menu);
    if (!g_ms_menu) { g_ms_act = 0; if (g_ms_vis && g_ms_hwnd) { ShowWindow(g_ms_hwnd, 0); g_ms_vis = 0; } }
}
int ms_is_multi(void) { static int lg; if (!lg++) mslog("Lua GetMultiScreen, mode", g_ms_mode); return g_ms_mode ? 1 : 0; }

/* Borderless window: with 2+ monitors the game is switched to windowed mode (borderless, covers the primary monitor) so that player 2
 * can use an additional swap chain. multiscreen.ini: Borderless=2 (default, only with 2+ monitors), 1 = always, 0 = never. */
static int ms_want_windowed(void) {
    int c = GetPrivateProfileIntA("multiscreen", "Borderless", 2, ".\\multiscreen.ini");
    return c == 1 || (c == 2 && ms_phys(0) >= 2);
}
static void ms_force_windowed(u32 *pp) {
    if (!pp || pp[8] || !ms_want_windowed()) return;
    pp[8] = 1; pp[12] = 0;
    if (pp[2] != 21 && pp[2] != 22) pp[2] = 22;
    mslog("device forced to borderless windowed, size", pp[0]);
}
static void ms_fit_game_window(void) {
    if (!g_game_hwnd || !g_windowed) return;
    SetWindowLongA(g_game_hwnd, -16, (int)0x90000000);
    SetWindowPos(g_game_hwnd, 0, 0, 0, GetSystemMetrics(0), GetSystemMetrics(1), 0x0060);
}
static void ms_free(void) {
    int i;
    if (g_ms_rt2) { REL(g_ms_rt2); g_ms_rt2 = 0; }
    if (g_ms_tex1) { REL(g_ms_tex1); g_ms_tex1 = 0; }
    if (g_ms_tex2) { REL(g_ms_tex2); g_ms_tex2 = 0; }
    if (g_ms_sc) { REL(g_ms_sc); g_ms_sc = 0; }
    for (i = 0; i < 2; i++) if (g_ms_sys[i]) { REL(g_ms_sys[i]); g_ms_sys[i] = 0; }
    g_ms_have = 0; g_ms_cur = 0;
}
static u32 ms_bb(void) { u32 s = 0; if (((STD int (*)(u32, u32, u32, u32, u32 *))g_dev_orig[18])(g_dev, 0, 0, 0, &s) < 0) return 0; return s; }
static int ms_rt(u32 s) { return ((STD int (*)(u32, u32, u32))g_dev_orig[37])(g_dev, 0, s); }
/* player 2's scene and HUD go to g_ms_rt2 (same size, format and multisampling as the back buffer, so MSAA works);
 * player 1 stays in the real back buffer. g_ms_tex1 is a non-multisampled copy used for the read-back. */
static int ms_res(void) {
    u32 bb, d[16]; int i, r;
    if (g_ms_have) return 1;
    bb = ms_bb(); if (!bb) { g_ms_status = 2; return 0; }
    for (i = 0; i < 16; i++) d[i] = 0;
    ((STD int (*)(u32, u32 *))(*(u32 **)bb)[12])(bb, d);
    g_ms_bbp = bb; REL(bb);
    g_ms_fmt = d[0]; g_ms_w = d[6]; g_ms_h = d[7];
    mslog("back buffer ms type", d[4]); mslog("  quality", d[5]);
    r = ((STD int (*)(u32, u32, u32, u32, u32, u32, u32, u32 *, void *))g_dev_orig[28])(g_dev, g_ms_w, g_ms_h, g_ms_fmt, d[4], d[5], 0, &g_ms_rt2, 0);
    if (r < 0) { mslog("CreateRenderTarget(player 2) failed", r); ms_free(); g_ms_status = 2; return 0; }
    r = ((STD int (*)(u32, u32, u32, u32, u32, u32, u32, u32 *, void *))g_dev_orig[28])(g_dev, g_ms_w, g_ms_h, g_ms_fmt, 0, 0, 0, &g_ms_tex1, 0);
    if (r < 0) { mslog("CreateRenderTarget(resolve) failed", r); ms_free(); g_ms_status = 2; return 0; }
    /* preferred path, all on the GPU: the game runs windowed (borderless), player 2 gets an additional swap chain on the 2nd window */
    if (g_windowed && g_ms_hwnd && g_ms_mw) {
        u32 p2[16]; for (i = 0; i < 16; i++) p2[i] = 0;
        p2[0] = g_ms_mw; p2[1] = g_ms_mh; p2[2] = g_ms_fmt; p2[3] = 1; p2[6] = 1; p2[7] = (u32)g_ms_hwnd; p2[8] = 1; p2[13] = 0x80000000;
        r = ((STD int (*)(u32, u32 *, u32 *))g_dev_orig[13])(g_dev, p2, &g_ms_sc);
        if (r >= 0 && g_ms_sc) { mslog("additional swap chain ok (GPU path), width", g_ms_mw); g_ms_have = 1; g_ms_status = 0; return 1; }
        mslog("CreateAdditionalSwapChain failed, using the slow copy path", r); g_ms_sc = 0;
    } else mslog("device is not windowed: slow copy path", g_windowed);
    /* size of the image that is read back for the 2nd monitor: Player2Width in multiscreen.ini (default 1920, 0 = full size) */
    g_ms_rw = GetPrivateProfileIntA("multiscreen", "Player2Width", 0, ".\\multiscreen.ini");
    if (!g_ms_rw || g_ms_rw >= g_ms_w) { g_ms_rw = g_ms_w; g_ms_rh = g_ms_h; }
    else { g_ms_rh = (g_ms_h * g_ms_rw + g_ms_w / 2) / g_ms_w; if (g_ms_rh < 1) g_ms_rh = 1; }
    if (g_ms_rw != g_ms_w) {
        r = ((STD int (*)(u32, u32, u32, u32, u32, u32, u32, u32 *, void *))g_dev_orig[28])(g_dev, g_ms_rw, g_ms_rh, g_ms_fmt, 0, 0, 0, &g_ms_tex2, 0);
        if (r < 0) { mslog("CreateRenderTarget(small) failed", r); ms_free(); g_ms_status = 2; return 0; }
    }
    mslog("read-back size", g_ms_rw); mslog("  x", g_ms_rh);
    for (i = 0; i < 2; i++)
        if (((STD int (*)(u32, u32, u32, u32, u32, u32 *, void *))g_dev_orig[36])(g_dev, g_ms_rw, g_ms_rh, g_ms_fmt, 2, &g_ms_sys[i], 0) < 0) { mslog("CreateOffscreenPlainSurface failed", i); ms_free(); g_ms_status = 2; return 0; }
    if (!g_ms_buf) g_ms_buf = VirtualAlloc(0, g_ms_w * g_ms_h * 4, 0x3000, 4);
    if (!g_ms_buf) { ms_free(); g_ms_status = 2; return 0; }
    mslog("resources ok, width", g_ms_w); mslog("  height", g_ms_h);
    g_ms_have = 1; g_ms_status = 0; return 1;
}
static int ms_win(void) {
    if (g_ms_hwnd) return 1;
    if (GetSystemMetrics(80) < 2) { if (g_ms_status != 3) mslog("no second monitor: Windows reports one", 1); g_ms_status = 3; return 0; }
    g_ms_mw = 0; EnumDisplayMonitors(0, 0, (void *)ms_enum, 0);
    if (!g_ms_mw) { g_ms_status = 3; return 0; }
    g_ms_hwnd = CreateWindowExA(0x08000088, "STATIC", "FlatOut player 2", 0x90000000, g_ms_mx, g_ms_my, g_ms_mw, g_ms_mh, 0, 0, 0, 0);
    if (!g_ms_hwnd) { g_ms_status = 4; mslog("CreateWindow failed", 0); return 0; }
    mslog("window on monitor, w", g_ms_mw); mslog(" h", g_ms_mh);
    g_ms_vis = 1; ShowWindow(g_ms_hwnd, 4);
    return 1;
}
static int q_res(void); static void q_free(void); static void pfx_out(void); static void pfx_free(void);
extern volatile int g_lin, g_lin_p;
/* start of a frame (diag_mark 1).
 * Multiscreen, 2 players: both views full screen, P1 on monitor 1, P2 on monitor 2 (as before).
 * v40 multiscreen, 3-4 players: P1 on monitor 1, P2 on monitor 2, P3 on monitor g_p3mon, P4 on the other one; a monitor with two players
 * is split (the first of them on top, the second below), a monitor with one player stays whole.
 * v40 one screen, 3-4 players: every view is drawn whole into its own target (P1 the back buffer, P2..P4 g_q_rt) with the normal HUD,
 * then each picture is scaled into its quarter of the back buffer (q_compose). */
static void ms_frame_begin(void) {
    u32 st = *(u32 *)0x9298FAC, lay = *(u32 *)0x715E68; int want, n = lay ? *(int *)(lay + 0x3C) : 0, m9 = st && *(u32 *)(st + 0x4B0) == 9, k, quad = 0;
    { static int lk = -1; int kk = (g_ms_mode ? 1 : 0) | (m9 ? 2 : 0) | (n << 4) | (g_np << 8);
      if (kk != lk) { lk = kk; mslog("frame state: mode", g_ms_mode); mslog("  game mode 9", m9); mslog("  layouts", n); mslog("  players", g_np); } }
    g_ms_fseen = 1;
    want = g_ms_mode && !g_ms_lobby && m9 && (n == 2 || ((n == 3 || n == 4) && n == g_np)) && g_dev && g_dev_orig;
    if (want && !(ms_win() && ms_res())) want = 0;
    if (!want && !g_ms_mode && m9 && (n == 3 || n == 4) && n == g_np && g_dev && g_dev_orig) {
        if (q_res()) { want = 1; quad = 1; }
        else { static int fl; if (!fl++) mslog("4-way split: resources failed, only player 1 is drawn", 0); }
    }
    g_q_act = quad; g_q_done = 0; g_q_bits = 0; g_q_early = 0;
    if (quad && g_q_wide < 0) { g_q_wide = GetPrivateProfileIntA("multiscreen", "ThreeWide", 1, ".\\multiscreen.ini") ? 1 : 0; mslog("ThreeWide", g_q_wide); }
    g_q_w3 = quad && n == 3 && g_q_wide > 0;
    if (want) {
        for (k = 0; k < 4; k++) { g_ms_tgt[k] = 0; g_ms_half[k] = 0; g_ms_shud[k] = 0; g_ms_pid[k] = 0; }
        if (quad) {
            if (g_q_shud < 0) { g_q_shud = GetPrivateProfileIntA("multiscreen", "QuarterSplitHud", 1, ".\\multiscreen.ini") ? 1 : 0; mslog("QuarterSplitHud", g_q_shud); }
            for (k = 0; k < n; k++) { u32 *e = (u32 *)(lay + 0x40 + 0x18 * k); e[0] = 0; e[1] = 0; e[2] = g_ms_w; e[3] = g_ms_h; g_ms_tgt[k] = k ? k + 1 : 0; g_ms_pid[k] = e[4]; g_ms_shud[k] = g_q_shud; }
            if (g_q_w3) {   /* v62: player 1 is drawn straight into the top half of the back buffer, as the upper player of a split screen for two
                             * (doubled camera aspect, split screen HUD); players 2 and 3 stay whole pictures that q_compose puts below */
                u32 *e = (u32 *)(lay + 0x40);
                e[3] = g_ms_h / 2; g_ms_half[0] = 1; g_ms_shud[0] = 0;
            }
            { static int lg = -1; if (lg != n * 2 + g_q_w3) { lg = n * 2 + g_q_w3; mslog(g_q_w3 ? "one screen, 3 players: player 1 wide on top, players 2 and 3 below" : "one screen, players in quarters", n); mslog("  split HUD in the quarters", g_q_shud); } }
        } else if (n >= 3 || g_monmask != 2) {
            int mon[4], cnt[3] = {0, 0, 0}, pos[4];
            for (k = 0; k < 4; k++) mon[k] = k && ((g_monmask >> k) & 1) ? 2 : 1;
            for (k = 0; k < n; k++) cnt[mon[k]]++;
            if (cnt[1] < 1 || cnt[1] > 2 || cnt[2] < 1 || cnt[2] > 2) {   /* not a valid arrangement: P1, P3 on monitor 1, P2, P4 on monitor 2 */
                mon[0] = 1; mon[1] = 2; mon[2] = 1; mon[3] = 2;
                { static int lg; if (!lg++) mslog("monitor arrangement not valid, default used, mask", g_monmask); }
            }
            cnt[1] = cnt[2] = 0;
            for (k = 0; k < n; k++) pos[k] = cnt[mon[k]]++;
            for (k = 0; k < n; k++) {
                u32 *e = (u32 *)(lay + 0x40 + 0x18 * k), h2 = g_ms_h / 2;
                e[0] = 0; e[2] = g_ms_w;
                if (cnt[mon[k]] == 2) { e[1] = pos[k] ? h2 : 0; e[3] = pos[k] ? g_ms_h - h2 : h2; g_ms_half[k] = 1; }
                else { e[1] = 0; e[3] = g_ms_h; }
                g_ms_tgt[k] = mon[k] == 2 ? 1 : 0; g_ms_pid[k] = e[4];
            }
            { static int lm = -1; if (lm != g_monmask * 8 + n) { lm = g_monmask * 8 + n; mslog("multiscreen players", n); mslog("  on monitor 2 (bits)", g_monmask); } }
        } else {
            u32 *e0 = (u32 *)(lay + 0x40), *e1 = (u32 *)(lay + 0x58);
            e0[0] = 0; e0[1] = 0; e0[2] = g_ms_w; e0[3] = g_ms_h;
            e1[0] = 0; e1[1] = 0; e1[2] = g_ms_w; e1[3] = g_ms_h;
            g_ms_tgt[1] = 1; g_ms_pid[0] = e0[4]; g_ms_pid[1] = e1[4];
        }
        if (!quad && !g_ms_vis) { ShowWindow(g_ms_hwnd, 4); g_ms_vis = 1; }
    } else if (g_ms_vis && g_ms_hwnd && !(g_ms_mode && g_ms_menu)) { ShowWindow(g_ms_hwnd, 0); g_ms_vis = 0; }
    g_ms_act = want;
    g_view = 0; g_ms_curhalf = want ? g_ms_half[0] : 0;
}
/* ---- v49: post effects per view. The HDR / bloom / motion blur chain of the game (created in 0x630AF0) keeps its state from frame to
 * frame in 13 textures (globals 0x734D90..0x734DC0) and a ping-pong index (0x734DD4). With several views drawn one after another in a
 * frame, a view continued the history of the previous view (motion blur of player 1 appeared in another player's view). Views 1..3 now
 * get their own copies of these textures (same size, format, usage; filled with the original's content once) and their own index;
 * they are swapped in around the scene pass of the view. PostFxPerView=0 in multiscreen.ini switches it off. ---- */
#define NPFX 13
static u32 g_pfx[4][NPFX], g_pfx_src[4][NPFX], g_pfx_save[NPFX]; static int g_pfx_idx[4], g_pfx_ok[4], g_pfx_on = -1, g_pfx_in = -1, g_pfx_sidx;
static void pfx_free(void) {
    int k, i;
    for (k = 0; k < 4; k++) { for (i = 0; i < NPFX; i++) if (g_pfx[k][i]) { REL(g_pfx[k][i]); g_pfx[k][i] = 0; } g_pfx_ok[k] = 0; }
}
static int pfx_make(int k) {
    int i, made = 0;
    for (i = 0; i < NPFX; i++) {
        u32 src = *(u32 *)(0x734D90 + 4 * i), d[8], lv, t = 0, s0 = 0, s1 = 0; int r;
        if (g_pfx[k][i]) { REL(g_pfx[k][i]); g_pfx[k][i] = 0; }
        g_pfx_src[k][i] = src;
        if (!src || ((STD u32 (*)(u32))(*(u32 **)src)[10])(src) != 3) continue;            /* GetType: D3DRTYPE_TEXTURE */
        memset(d, 0, sizeof d);
        if (((STD int (*)(u32, u32, u32 *))(*(u32 **)src)[17])(src, 0, d) < 0) continue;   /* GetLevelDesc(0) */
        lv = ((STD u32 (*)(u32))(*(u32 **)src)[13])(src);                                   /* GetLevelCount */
        r = ((STD int (*)(u32, u32, u32, u32, u32, u32, u32, u32 *, void *))g_dev_orig[23])(g_dev, d[6], d[7], lv, d[2], d[0], d[3], &t, 0);
        if (r < 0 || !t) { mslog("post effects per view: CreateTexture failed, texture", i); continue; }
        if (((STD int (*)(u32, u32, u32 *))(*(u32 **)src)[18])(src, 0, &s0) >= 0 && ((STD int (*)(u32, u32, u32 *))(*(u32 **)t)[18])(t, 0, &s1) >= 0)
            ((STD int (*)(u32, u32, const u32 *, u32, const u32 *, u32))g_dev_orig[34])(g_dev, s0, 0, s1, 0, 0);
        if (s0) REL(s0);
        if (s1) REL(s1);
        g_pfx[k][i] = t; made++;
    }
    g_pfx_idx[k] = *(int *)0x734DD4;
    g_pfx_ok[k] = 1;
    { static int lg; if (lg++ < 4) { mslog("post effects per view: textures for view", k + 1); mslog("  copies made", made); } }
    return made;
}
static void pfx_in(int k) {
    int i, chg = 0;
    if (g_pfx_on < 0) { g_pfx_on = GetPrivateProfileIntA("multiscreen", "PostFxPerView", 1, ".\\multiscreen.ini"); mslog("PostFxPerView", g_pfx_on); }
    if (!g_pfx_on || k < 1 || k > 3 || !g_dev || !g_dev_orig || g_pfx_in >= 0) return;
    for (i = 0; i < NPFX; i++) if (g_pfx_src[k][i] != *(u32 *)(0x734D90 + 4 * i)) chg = 1;
    if (!g_pfx_ok[k] || chg) pfx_make(k);
    for (i = 0; i < NPFX; i++) { g_pfx_save[i] = *(u32 *)(0x734D90 + 4 * i); if (g_pfx[k][i]) *(u32 *)(0x734D90 + 4 * i) = g_pfx[k][i]; }
    g_pfx_sidx = *(int *)0x734DD4; *(int *)0x734DD4 = g_pfx_idx[k];
    g_pfx_in = k;
}
static void pfx_out(void) {
    int i, k = g_pfx_in;
    if (k < 0) return;
    g_pfx_idx[k] = *(int *)0x734DD4;
    for (i = 0; i < NPFX; i++) *(u32 *)(0x734D90 + 4 * i) = g_pfx_save[i];
    *(int *)0x734DD4 = g_pfx_sidx;
    g_pfx_in = -1;
}
/* ---- v51: radial blur ("motion blur") per view. 0x48A8F0 puts the blur strength of every local player (from his car's speed,
 * [player+0x91C]) into the array 0x734D60[0..n-1] (renderer vtable+0x174 = 0x62DD70), but the post effect pass (0x630A4B) only reads
 * 0x734D60[0]: every view was blurred by player 1's speed. For the pass of view k its own value is put into [0] and put back after it.
 * BlurPerView=0 in multiscreen.ini switches it off. ---- */
static int g_blur_on = -1, g_blur_in; static float g_blur_save;
static void blur_in(int k) {
    float *a = (float *)0x734D60;
    if (g_blur_on < 0) { g_blur_on = GetPrivateProfileIntA("multiscreen", "BlurPerView", 1, ".\\multiscreen.ini"); mslog("BlurPerView", g_blur_on); }
    if (!g_blur_on || k < 1 || k > 3 || g_blur_in) return;
    g_blur_save = a[0]; a[0] = a[k]; g_blur_in = 1;
    { static int lg; if (lg++ < 3) { mslog("blur per view: view", k + 1); } }
}
static void blur_out(void) { if (g_blur_in) { *(float *)0x734D60 = g_blur_save; g_blur_in = 0; } }
/* s_rf, before the scene pass of view k (k >= 1) */
void rf_view(int k) { g_view = k >= 0 && k < 4 ? k : 0; g_ms_curhalf = g_ms_act ? g_ms_half[g_view] : 0; pfx_in(g_view); blur_in(g_view); }
void ms_pass_end(int pass) {      /* after the scene pass of view pass-1: make sure the real back buffer is the render target again */
    pfx_out(); blur_out();
    if (!g_ms_act || pass < 2 || pass > 4 || !g_ms_tgt[pass - 1]) return;
    ms_rt(g_ms_bbp);
}
/* surface of a target number (see g_ms_tgt) */
static u32 ms_tsurf(int t) { return t == 1 ? g_ms_rt2 : (t >= 2 && t <= 4) ? g_q_rt[t - 2] : g_ms_bbp; }
static int ms_vidx(u32 pid) { int k; if (!pid) return -1; for (k = 0; k < 4; k++) if (pid == g_ms_pid[k]) return k; return -1; }
static int ms_idx(u32 pid) { int k = ms_vidx(pid); return k < 0 ? 0 : g_ms_tgt[k]; }
static int g_hud_k = -1;           /* v51: view whose HUD is being drawn (-1 none) */
void ms_panel_begin(u32 pid) { int t; g_hud_k = g_ms_act ? ms_vidx(pid) : -1; if (g_ms_act && (t = ms_idx(pid)) != 0) ms_rt(ms_tsurf(t)); }
/* ---- v51: HUD particles (the nitro flames at the meter) go into one shared particle system ([0x9298FF8], emitted by 0x4EE080, drawn
 * once per frame by 0x4ED550 after all views, on the back buffer). One screen, 3-4 players: every view's HUD is drawn as a whole screen,
 * so the flames of all players landed at the same place, and after the quarters were composed that was player 4's quarter. The emit
 * position is now put into the quarter of the player whose HUD emits it. Multiscreen: flames of a view drawn into another target than the
 * back buffer of monitor 1 would appear on monitor 1, they are not emitted. HudFxFix=0 in multiscreen.ini switches it off.
 * Returns 0 = do not emit. ---- */
/* ---- v52: "viewport fade" (black flash of a player who presses reset, 0x4896E0) is drawn after all views on the back buffer, in the
 * player's layout rectangle. One screen, 3-4 players: that rectangle is the whole screen (each view is drawn whole), so every quarter went
 * black; after the quarters are composed it is now his quarter. Multiscreen: a view drawn into another target (monitor 2) would darken
 * monitor 1, so it gets an empty rectangle. FadeFix=0 in multiscreen.ini switches it off. ---- */
static int g_fade_on = -1, g_fade_r[4];
int *fade_rect(int *r, int k) {
    if (g_fade_on < 0) { g_fade_on = GetPrivateProfileIntA("multiscreen", "FadeFix", 1, ".\\multiscreen.ini"); mslog("FadeFix", g_fade_on); }
    if (!g_fade_on || !g_ms_act || k < 0 || k > 3) return r;
    if (g_q_act) {
        int W = (int)g_ms_w, H = (int)g_ms_h, hw = W / 2, hh = H / 2;
        if (!g_q_done) return r;
        (void)W; (void)H; (void)hw; (void)hh;
        q_cell(k, g_fade_r);
        { static int lg; if (lg++ < 2) mslog("reset fade put into the quarter of view", k + 1); }
        return g_fade_r;
    }
    if (g_ms_tgt[k]) { g_fade_r[0] = g_fade_r[1] = g_fade_r[2] = g_fade_r[3] = 0; { static int lg; if (!lg++) mslog("reset fade of a view on monitor 2 not drawn on monitor 1, view", k + 1); } return g_fade_r; }
    return r;
}
/* v52: the quarter targets and the per-view post effect copies are freed when no race is drawn (after a race, before the next track
 * is loaded): the game is a 32-bit program and every bit of memory it can use while loading counts */
static int g_norace;
static void q_idle_free(int race) {
    if (race) { g_norace = 0; return; }
    if (++g_norace != 30) return;
    if (g_q_have > 0 || g_pfx_ok[1] || g_pfx_ok[2] || g_pfx_ok[3]) {
        mslog("no race: extra render targets freed", g_q_have);
        if (g_q_act) { g_q_act = 0; g_ms_act = 0; }
        q_free(); g_q_have = 0; pfx_out(); pfx_free();
    }
}
static void q_idle_tick(void) { q_idle_free(g_ms_fseen); }
static void lmode_key(void) { if (GetAsyncKeyState(0x78) & 1) { g_lmode = (g_lmode + 1) % 4; mslog("F9 pressed, listener test mode", g_lmode); } }
/* v57: F10 in a race: bypass on / off for every engine DSP slot that is attached to a group (test: is an effect silencing an engine?) */
static int g_dsp_byp;
static void dspbyp_key(void) {
    u32 pool; int i, c;
    if (!(GetAsyncKeyState(0x79) & 1)) return;
    pool = *(u32 *)0x9298FB0; if (!pool) return;
    g_dsp_byp ^= 1; c = *(int *)pool;
    for (i = 0; i < c && i < 37; i++) {
        u32 sl = pool + 0x10 + 0x130 * i, d = *(u32 *)sl;
        if (!d || !*(u8 *)(sl + 0x10C)) continue;
        ((STD int (*)(u32, u32))0x608424)(d, g_dsp_byp ? 1 : *(u8 *)(sl + 0x10D));
        mslog("F10: engine DSP slot", i); mslog(g_dsp_byp ? "  bypassed" : "  restored", *(u8 *)(sl + 0x10D));
    }
    if (!c) mslog("F10: no engine DSP slots", 0);
}

static void dbg_keys_tick(void)
{
    static int dk = -1;
    if (dk < 0) { dk = (int)GetPrivateProfileIntA("multiscreen", "DebugKeys", 0, ".\\multiscreen.ini"); mslog("DebugKeys", dk); }
    if (dk) { lmode_key(); dspbyp_key(); }
}
/* ---- v56: engine sound of 3-4 players. The engine of a human car is played in the FMOD channel group named "PLR_ENG" (0x41AD06),
 * looked up by name (0x420F50), so all human cars share one group. Every human car adds its own engine-bay DSP and "PlayerEngineHighPass"
 * DSP to its group (0x419570 / 0x4197D0 with [car sound+0x194]; for every human car since the v29a patch at 0x41ADA4). With 3 cars the
 * engines went through 3 high-pass filters and 3 engine-bay effects in a row and could not be heard (the FMOD channels themselves were
 * fine and audible, the listener count made no difference). Now every human car gets its own group: PLR_ENG, PLR_EN2, PLR_EN3, PLR_EN4
 * (the first name not in the game's group list; the group is released with its car, which removes the name). EngineGroups=0 = shared. ---- */
static int g_sdsp = -1;
int split_dsp_mode(void) {
    if (g_sdsp < 0) { g_sdsp = GetPrivateProfileIntA("multiscreen", "SplitEngineDsp", 0, ".\\multiscreen.ini"); mslog("SplitEngineDsp", g_sdsp); }
    mslog(g_sdsp ? "engine DSPs: only entry 2 attached (old)" : "engine DSPs: none attached in split screen", g_sdsp);
    return g_sdsp;
}
/* ---- v61: frag derby (deathmatch derby) in split screen / multiscreen with the rules of the network game. Called by the FNET hooks in
 * payload.s at the 8 places where the game picks the network or the single player rules with "game mode == 5". Returns 1 when the
 * race is a split screen frag derby (ctx+0x4B0 mode 9, ctx+0x514 rules 3 = derby, ctx+0x51C derby type 3 = frag) and
 * FragDerbyOnline=1 (default) in multiscreen.ini; the hook then takes the branch of the network game. Every site is logged once,
 * site 6 (score manager set up, once per race) also logs the time limit in minutes (PreRace.Laps = ctx+0x4D4). ---- */
static int g_fn_on = -1;
static u32 g_fn_logged;
int fragnet_on(int site) {
    u32 ctx = *(u32 *)0x9298FAC;
    if (!ctx || *(int *)(ctx + 0x4B0) != 9 || *(int *)(ctx + 0x514) != 3 || *(int *)(ctx + 0x51C) != 3) return 0;
    if (g_fn_on < 0) { g_fn_on = GetPrivateProfileIntA("multiscreen", "FragDerbyOnline", 1, ".\\multiscreen.ini"); mslog("FragDerbyOnline", g_fn_on); }
    if (!g_fn_on) return 0;
    if (site == 6) mslog("frag derby with network rules: time limit, minutes", *(int *)(ctx + 0x4D4));
    else if (site > 0 && site < 32 && !(g_fn_logged & (1u << site))) { g_fn_logged |= 1u << site; mslog("frag derby with network rules: site", site); }
    return 1;
}
static int g_eg_on = -1;
static const char g_eg_names[4][8] = {"PLR_ENG", "PLR_EN2", "PLR_EN3", "PLR_EN4"};
u32 eng_group_name(void) {
    int i;
    if (g_eg_on < 0) { g_eg_on = GetPrivateProfileIntA("multiscreen", "EngineGroups", 1, ".\\multiscreen.ini"); mslog("EngineGroups", g_eg_on); }
    if (!g_eg_on) return 0x6DC9A8;
    for (i = 0; i < 4; i++) if (!((u32 (*)(const char *))0x420F50)(g_eg_names[i])) { mslog("player engine group", i + 1); return (u32)g_eg_names[i]; }
    mslog("player engine group: all names in use, shared", 0);
    return 0x6DC9A8;
}
static int g_hfx_on = -1;
int hfx_emit(float *pos) {
    int k = g_hud_k; float vw = *(float *)0x716030, vh = *(float *)0x716034;
    if (g_hfx_on < 0) { g_hfx_on = GetPrivateProfileIntA("multiscreen", "HudFxFix", 1, ".\\multiscreen.ini"); mslog("HudFxFix", g_hfx_on); }
    if (!g_hfx_on || !g_ms_act || k < 0 || k > 3 || !pos) return 1;
    if (g_q_act) {
        if (!(vw > 0.0f) || !(vh > 0.0f)) return 1;
        int c[4];
        if (g_q_w3 && k == 0) return 1;      /* v62: the wide player 1 has his HUD laid out in his own half already */
        if (!g_ms_w || !g_ms_h) return 1;
        q_cell(k, c);
        pos[0] = pos[0] * ((float)c[2] / (float)g_ms_w) + vw * ((float)c[0] / (float)g_ms_w);
        pos[1] = pos[1] * ((float)c[3] / (float)g_ms_h) + vh * ((float)c[1] / (float)g_ms_h);
        { static int lg; if (lg++ < 2) mslog("HUD particles moved into the quarter of view", k + 1); }
        return 1;
    }
    if (g_ms_tgt[k]) { static int lg; if (!lg++) mslog("HUD particles of a view on another target not emitted, view", k + 1); return 0; }
    return 1;
}
void ms_panel_end(u32 pid)   {
    int k;
    g_hud_k = -1;
    if (!g_ms_act) return;
    if (ms_idx(pid)) ms_rt(g_ms_bbp);
    /* one screen, 3-4 players: when every player's HUD is drawn, put the pictures into their quarters (before menus / countdown are drawn on top) */
    if (g_q_act && (k = ms_vidx(pid)) >= 0) {
        u32 lay = *(u32 *)0x715E68; int n = lay ? *(int *)(lay + 0x3C) : 0;
        g_q_bits |= 1 << k;
        if (n >= 3 && g_q_bits == (1 << n) - 1) {
            if (g_q_early) {   /* v63: the HUDs are back (menu closed; pictures were already put together after the scene in this frame):
                                * from the next frame on they are put together after the HUDs again */
                g_q_hudless = 0; g_q_early = 0; mslog("one screen 3-4 players: HUDs drawn again, pictures put together after the HUDs", 0);
            } else if (!g_q_done) q_compose(1);
        }
    }
}
/* the HUD of this player is drawn as in split screen: his view is half of a monitor, or (v50) a quarter of one screen; 0 for a whole monitor.
 * The aspect (g_ms_half / g_ms_curhalf) is not changed for a quarter: it keeps the 16:9 of a whole screen. */
int ms_half(u32 pid) { int k = g_ms_act ? ms_vidx(pid) : -1; return k < 0 ? 0 : (g_ms_half[k] || g_ms_shud[k]); }
/* called by h_SetRenderTarget: during the pass of a view that has its own target the back buffer is replaced by that target */
static u32 ms_rt_sub(u32 s) {
    if (g_ms_act && g_pass == 2 && g_ms_tgt[g_view] && g_ms_bbp && s == g_ms_bbp) { if (!g_ms_n2++) mslog("player 2 pass redirected to its own target", 1); return ms_tsurf(g_ms_tgt[g_view]); }
    return s;
}
/* ---- 2nd monitor in the lobby: no copy of the menu, an idle screen with a background picture and a "choose car" card.
 * The picture is read from a loose file (multiscreen.ini Player2Background, multiscreen_bg.tga/.bmp, data/menu/*.tga); the game's own files are
 * inside BFS archives, so they are only found if they were extracted. Without a picture a dark racing-style background is drawn.
 * Everything is composed once into a memory bitmap and then only copied (BitBlt) to the window. ---- */
typedef STD void *(*fn_cdc)(void *);
typedef STD void *(*fn_dibs)(void *, const void *, u32, void **, void *, u32);
typedef STD int (*fn_deldc)(void *);
typedef STD int (*fn_bitblt)(void *, int, int, int, int, void *, int, int, u32);
typedef STD int (*fn_ell)(void *, int, int, int, int);
typedef STD int (*fn_rr)(void *, int, int, int, int, int, int);
typedef STD void *(*fn_gso)(int);
typedef STD int (*fn_rf)(void *, void *, u32, u32 *, void *);
typedef STD u32 (*fn_gfs)(void *, u32 *);
typedef STD int (*fn_ch)(void *);
typedef STD int (*fn_vf)(void *, u32, u32);
typedef STD void (*fn_sleep)(u32);
typedef STD u32 (*fn_gps)(const char *, const char *, const char *, char *, u32, const char *);
static fn_cdc p_cdc; static fn_dibs p_dibs; static fn_deldc p_deldc; static fn_bitblt p_bitblt; static fn_ell p_ell; static fn_rr p_rr; static fn_gso p_gso;
static fn_rf p_rf; static fn_gfs p_gfs; static fn_ch p_ch; static fn_vf p_vf; static fn_sleep p_sleep; static fn_gps p_gps;
static int g_api;
static int ms_api(void) {
    void *k, *g;
    if (g_api) return g_api > 0;
    g_api = -1;
    k = LoadLibraryA("kernel32.dll"); g = LoadLibraryA("gdi32.dll");
    if (!k || !g) return 0;
    p_rf = (fn_rf)GetProcAddress(k, "ReadFile"); p_gfs = (fn_gfs)GetProcAddress(k, "GetFileSize"); p_ch = (fn_ch)GetProcAddress(k, "CloseHandle");
    p_vf = (fn_vf)GetProcAddress(k, "VirtualFree"); p_sleep = (fn_sleep)GetProcAddress(k, "Sleep"); p_gps = (fn_gps)GetProcAddress(k, "GetPrivateProfileStringA");
    p_cdc = (fn_cdc)GetProcAddress(g, "CreateCompatibleDC"); p_dibs = (fn_dibs)GetProcAddress(g, "CreateDIBSection"); p_deldc = (fn_deldc)GetProcAddress(g, "DeleteDC");
    p_bitblt = (fn_bitblt)GetProcAddress(g, "BitBlt"); p_ell = (fn_ell)GetProcAddress(g, "Ellipse"); p_rr = (fn_rr)GetProcAddress(g, "RoundRect"); p_gso = (fn_gso)GetProcAddress(g, "GetStockObject");
    if (p_rf && p_gfs && p_ch && p_vf && p_sleep && p_gps && p_cdc && p_dibs && p_deldc && p_bitblt && p_ell && p_rr && p_gso) g_api = 1;
    else mslog("idle screen: gdi/kernel functions missing", 0);
    return g_api > 0;
}
static void ms_idle(void) { if (ms_api()) p_sleep(7); }

static u32 rd32(const u8 *d) { return d[0] | (d[1] << 8) | (d[2] << 16) | ((u32)d[3] << 24); }
/* TGA (truecolor 24/32 bit, plain or RLE) -> top-down BGRA */
static u32 *ms_dec_tga(const u8 *d, u32 n, int *pw, int *ph) {
    int idlen = d[0], ctype = d[1], itype = d[2], cmlen = d[5] | (d[6] << 8), cmbits = d[7];
    int w = d[12] | (d[13] << 8), h = d[14] | (d[15] << 8), bpp = d[16], top = (d[17] >> 5) & 1, bytes, total, i = 0;
    u32 pos, *out;
    if (n < 18 || (itype != 2 && itype != 10) || (bpp != 24 && bpp != 32) || w < 1 || h < 1 || w > 8192 || h > 8192) return 0;
    bytes = bpp / 8; total = w * h;
    pos = 18 + idlen + (ctype ? cmlen * ((cmbits + 7) / 8) : 0);
    out = (u32 *)VirtualAlloc(0, total * 4, 0x3000, 4); if (!out) return 0;
    while (i < total) {
        u32 px = 0; int cnt, rle = 0;
        if (itype == 10) { if (pos >= n) break; cnt = d[pos++]; rle = cnt & 0x80; cnt = (cnt & 0x7F) + 1; } else cnt = total - i;
        if (rle) { if (pos + bytes > n) break; px = 0xFF000000u | d[pos] | (d[pos + 1] << 8) | (d[pos + 2] << 16); pos += bytes; }
        while (cnt-- > 0 && i < total) {
            int row, col;
            if (!rle) { if (pos + bytes > n) { i = total; break; } px = 0xFF000000u | d[pos] | (d[pos + 1] << 8) | (d[pos + 2] << 16); pos += bytes; }
            row = i / w; col = i - row * w; if (!top) row = h - 1 - row;
            out[row * w + col] = px; i++;
        }
    }
    *pw = w; *ph = h; return out;
}
/* BMP (uncompressed 24/32 bit) -> top-down BGRA */
static u32 *ms_dec_bmp(const u8 *d, u32 n, int *pw, int *ph) {
    int w, h, bpp, top = 0, x, y, bytes; u32 off, stride, *out;
    if (n < 54 || d[0] != 'B' || d[1] != 'M') return 0;
    off = rd32(d + 10); w = (int)rd32(d + 18); h = (int)rd32(d + 22); bpp = d[28] | (d[29] << 8);
    if (h < 0) { h = -h; top = 1; }
    if (rd32(d + 30) != 0 || (bpp != 24 && bpp != 32) || w < 1 || h < 1 || w > 8192 || h > 8192) return 0;
    bytes = bpp / 8; stride = (((u32)w * bpp + 31) / 32) * 4;
    if (off + stride * (u32)h > n) return 0;
    out = (u32 *)VirtualAlloc(0, w * h * 4, 0x3000, 4); if (!out) return 0;
    for (y = 0; y < h; y++) {
        const u8 *r = d + off + (u32)(top ? y : h - 1 - y) * stride;
        for (x = 0; x < w; x++) out[y * w + x] = 0xFF000000u | r[x * bytes] | (r[x * bytes + 1] << 8) | (r[x * bytes + 2] << 16);
    }
    *pw = w; *ph = h; return out;
}
static u32 *ms_try_img(const char *path, int *pw, int *ph) {
    void *f; u32 n, got = 0; u8 *b; u32 *img;
    f = CreateFileA(path, 0x80000000, 1, 0, 3, 0x80, 0);
    if (!f || f == (void *)-1) return 0;
    n = p_gfs(f, 0);
    if (n == 0xFFFFFFFFu || n < 32 || n > 0x6000000) { p_ch(f); return 0; }
    b = (u8 *)VirtualAlloc(0, n, 0x3000, 4);
    if (!b) { p_ch(f); return 0; }
    if (!p_rf(f, b, n, &got, 0) || got != n) { p_ch(f); p_vf(b, 0, 0x8000); return 0; }
    p_ch(f);
    img = (b[0] == 'B' && b[1] == 'M') ? ms_dec_bmp(b, n, pw, ph) : ms_dec_tga(b, n, pw, ph);
    p_vf(b, 0, 0x8000);
    return img;
}
static u32 *ms_load_bg(int *pw, int *ph) {
    static const char *def[] = { "multiscreen_bg.tga", "multiscreen_bg.bmp", "data/menu/menu_background.tga", "data/menu/loading_ai1.tga",
        "data/menu/next_race_bg.tga", "data/menu/canvas_bg.tga", "data/menu/carshop_street_bg.tga", "data/menu/upg_shop_bg.tga", 0 };
    char ini[260]; int i; u32 *img;
    ini[0] = 0; p_gps("multiscreen", "Player2Background", "", ini, 260, ".\\multiscreen.ini");
    if (ini[0] == 'n' && ini[1] == 'o' && ini[2] == 'n' && ini[3] == 'e' && !ini[4]) { mslog("panel background: off (ini)", 0); return 0; }
    if (ini[0]) { img = ms_try_img(ini, pw, ph); if (img) { mslog("panel background: ini file", *pw); return img; } mslog("panel background: ini file not usable", 0); }
    for (i = 0; def[i]; i++) { img = ms_try_img(def[i], pw, ph); if (img) { mslog("panel background: default file no", i); return img; } }
    mslog("panel background: no picture file found, drawing the built-in one", 0);
    return 0;
}


/* ---- Script patcher / loose script loader (hooks in payload.s: s_loadfile at the entry of the engine's luaL_loadfile, ss_reader instead of its
 * chunk reader). The engine reads scripts only from the BFS archives, and the original scripts must stay the way the game ships them, so:
 *  1. data/scripts/<name>.bed that has hunks in data/splitscreen/splitscreen.patch: the ORIGINAL text is read by the engine as usual, the reader
 *     wrapper collects all of it, applies the hunks (find the anchor text, replace it) and hands the patched text to the Lua compiler.
 *     If one anchor is not found exactly once (the developers changed that spot) nothing of that script is patched and it is logged.
 *  2. data/splitscreen/<anything>.bed (e.g. dofile("data/splitscreen/lobby.bed")): new code that exists only on the disk, read from there.
 *  3. v59: data/music/<name>.bed (playlist_title / playlist_ingame / playlist_stunt): read from the game folder when the file is there,
 *     otherwise the engine reads it from the BFS archives as usual.
 * multiscreen.ini: ScriptOverride=0 turns all of this off. ---- */
char g_ss_name[300]; u32 g_ss_size;
static u8 *g_ss_buf; static int g_ss_on = -1;
static int ss_starts(const char *s, const char *p) { while (*p) if (*s++ != *p++) return 0; return 1; }
/* request -> 1: file on the disk (path in out), 2: a script of data/scripts (its name in out), 0: not ours. Lower case, '/' separators */
static int ss_map(const char *req, char *out) {
    char low[260]; int i, n, k;
    if (!req) return 0;
    for (i = 0; req[i] && i < 255; i++) { char c = req[i]; if (c == '\\') c = '/'; if (c >= 'A' && c <= 'Z') c += 32; low[i] = c; }
    low[i] = 0; n = i;
    if (n < 8 || low[n - 4] != '.' || low[n - 3] != 'b' || low[n - 2] != 'e' || low[n - 1] != 'd') return 0;
    if (ss_starts(low, "data/splitscreen/")) { for (k = 0; k <= n; k++) out[k] = low[k]; return 1; }
    if (ss_starts(low, "data/music/")) { for (k = 0; k <= n; k++) out[k] = low[k]; return 3; }   /* v59: loose playlist first, else the BFS */
    if (ss_starts(low, "data/scripts/")) {
        const char *b = low + 13; int j = 0;
        for (k = 0; b[k]; k++) if (b[k] == '/') return 0;        /* only the scripts directly in data/scripts */
        for (k = 0; b[k]; k++) out[j++] = b[k];
        out[j] = 0; return 2;
    }
    return 0;
}
static u8 *ss_read(const char *path, u32 *pn) {
    void *f; u32 n, got = 0; u8 *b;
    f = CreateFileA(path, 0x80000000, 1, 0, 3, 0x80, 0);
    if (!f || f == (void *)-1) return 0;
    n = p_gfs(f, 0);
    if (n == 0xFFFFFFFFu || n == 0 || n > 0x1000000) { p_ch(f); return 0; }
    b = (u8 *)VirtualAlloc(0, n, 0x3000, 4);
    if (!b) { p_ch(f); return 0; }
    if (!p_rf(f, b, n, &got, 0) || got != n) { p_ch(f); p_vf(b, 0, 0x8000); return 0; }
    p_ch(f); *pn = n; return b;
}

/* ---- the patch file: "@@@@ file <name>" / "@@@@ find" / "@@@@ with" / "@@@@ append"; the text of a block runs up to the next marker line ---- */
#define PT_MAXH 160
#define PT_MAXF 16
typedef struct { const char *find, *with; u32 flen, wlen; int append; } PtHunk;
typedef struct { char name[48]; int first, count; } PtFile;
static PtHunk g_pt_h[PT_MAXH]; static int g_pt_nh;
static PtFile g_pt_f[PT_MAXF]; static int g_pt_nf; static int g_pt_loaded;
static int g_pt_on, g_pt_state, g_pt_idx;
static u8 *g_pt_raw, *g_pt_out; static u32 g_pt_cap = 0x800000;

static void pt_parse(u8 *t, u32 len) {          /* t: patch text without CR */
    u32 i = 0, bs = 0; int mode = 0; PtHunk *cur = 0; int nf_open = 0;
#define PT_CLOSE(end) do { if (cur) { if (mode == 1) { cur->find = (const char *)t + bs; cur->flen = (end) - bs; } else { cur->with = (const char *)t + bs; cur->wlen = (end) - bs; } } } while (0)
    while (i < len) {
        u32 ls = i, le = i; int j;
        while (le < len && t[le] != '\n') le++;
        i = le < len ? le + 1 : le;
        if (le - ls >= 5 && t[ls] == '@' && t[ls + 1] == '@' && t[ls + 2] == '@' && t[ls + 3] == '@' && t[ls + 4] == ' ') {
            const u8 *w = t + ls + 5; u32 wl = le - ls - 5;
            PT_CLOSE(ls); mode = 0;
            if (wl > 5 && w[0] == 'f' && w[1] == 'i' && w[2] == 'l' && w[3] == 'e' && w[4] == ' ') {
                if (g_pt_nf >= PT_MAXF) break;
                { PtFile *f = &g_pt_f[g_pt_nf++]; u32 k; for (k = 0; k < 47 && k + 5 < wl; k++) { char c = (char)w[5 + k]; if (c >= 'A' && c <= 'Z') c += 32; f->name[k] = c; } f->name[k] = 0; f->first = g_pt_nh; f->count = 0; nf_open = 1; }
                cur = 0;
            } else if (nf_open && g_pt_nh < PT_MAXH && wl == 4 && w[0] == 'f' && w[1] == 'i' && w[2] == 'n' && w[3] == 'd') {
                cur = &g_pt_h[g_pt_nh++]; cur->find = cur->with = 0; cur->flen = cur->wlen = 0; cur->append = 0; g_pt_f[g_pt_nf - 1].count++; mode = 1; bs = i;
            } else if (cur && wl == 4 && w[0] == 'w' && w[1] == 'i' && w[2] == 't' && w[3] == 'h') {
                mode = 2; bs = i;
            } else if (nf_open && g_pt_nh < PT_MAXH && wl == 6 && w[0] == 'a' && w[1] == 'p' && w[2] == 'p') {
                cur = &g_pt_h[g_pt_nh++]; cur->find = 0; cur->flen = 0; cur->append = 1; g_pt_f[g_pt_nf - 1].count++; mode = 2; bs = i;
            } else cur = 0;
            (void)j;
        }
    }
    PT_CLOSE(len);
#undef PT_CLOSE
}
static void pt_load(void) {
    u32 n = 0, i, k; u8 *b;
    g_pt_loaded = 1;
    b = ss_read("data/splitscreen/splitscreen.patch", &n);
    if (!b) { mslog("splitscreen.patch not found: scripts are loaded as they are", 0); return; }
    for (i = 0, k = 0; i < n; i++) if (b[i] != '\r') b[k++] = b[i];
    pt_parse(b, k);                               /* the text stays allocated: the hunks point into it */
    mslog("splitscreen.patch: scripts", g_pt_nf); mslog("splitscreen.patch: hunks", g_pt_nh);
}
/* position of the only occurrence of the anchor in t, or -1 (none, or more than one) */
static int pt_unique(const u8 *t, u32 tl, const char *f, u32 fl) {
    u32 i, j; int pos = -1;
    if (!fl || fl > tl) return -1;
    for (i = 0; i + fl <= tl; i++) {
        if (t[i] != (u8)f[0]) continue;
        for (j = 1; j < fl && t[i + j] == (u8)f[j]; j++) ;
        if (j == fl) { if (pos >= 0) return -1; pos = (int)i; }
    }
    return pos;
}
/* apply the hunks of one script: in = original text (CR removed, ends with '\n'), out gets the patched text; returns its length or -1 */
static int pt_apply(const PtFile *pf, const u8 *in, u32 il, u8 *out, u32 ocap) {
    int pos[PT_MAXH], ord[PT_MAXH], n = 0, i, j; u32 o = 0, cur = 0;
    for (i = 0; i < pf->count; i++) {
        const PtHunk *h = &g_pt_h[pf->first + i];
        if (h->append) continue;
        pos[i] = pt_unique(in, il, h->find, h->flen);
        if (pos[i] < 0) { mslog("patch hunk does not match exactly once, number", i + 1); return -1; }
        ord[n++] = i;
    }
    for (i = 1; i < n; i++) { int v = ord[i]; for (j = i - 1; j >= 0 && pos[ord[j]] > pos[v]; j--) ord[j + 1] = ord[j]; ord[j + 1] = v; }
    for (i = 1; i < n; i++) if ((u32)pos[ord[i]] < (u32)pos[ord[i - 1]] + g_pt_h[pf->first + ord[i - 1]].flen) { mslog("patch hunks overlap, number", ord[i] + 1); return -1; }
    for (i = 0; i < n; i++) {
        const PtHunk *h = &g_pt_h[pf->first + ord[i]]; u32 k;
        if (o + (u32)pos[ord[i]] - cur + h->wlen + 1 > ocap) return -1;
        for (k = cur; k < (u32)pos[ord[i]]; k++) out[o++] = in[k];
        for (k = 0; k < h->wlen; k++) out[o++] = (u8)h->with[k];
        cur = (u32)pos[ord[i]] + h->flen;
    }
    if (o + (il - cur) + 1 > ocap) return -1;
    for (; cur < il; cur++) out[o++] = in[cur];
    for (i = 0; i < pf->count; i++) {
        const PtHunk *h = &g_pt_h[pf->first + i]; u32 k;
        if (!h->append) continue;
        if (o + h->wlen + 1 > ocap) return -1;
        for (k = 0; k < h->wlen; k++) out[o++] = (u8)h->with[k];
    }
    return (int)o;
}

/* called by s_loadfile with the requested file name at every luaL_loadfile: returns the script text for files that exist only on the disk
 * (g_ss_size bytes, chunk name in g_ss_name), otherwise 0; for patched scripts it only arms the reader wrapper (ss_reader) */
void *ss_find(const char *req) {
    char path[300]; u32 n = 0; int i, kind;
    g_pt_on = 0; g_pt_state = 0;
    if (g_ss_on < 0) { g_ss_on = GetPrivateProfileIntA("multiscreen", "ScriptOverride", 1, ".\\multiscreen.ini"); if (g_ss_on) mslog("script patcher on", 1); }
    if (!g_ss_on) return 0;
    kind = ss_map(req, path);
    if (!kind || !ms_api()) return 0;
    if (kind == 2) {
        if (!g_pt_loaded) pt_load();
        for (i = 0; i < g_pt_nf; i++) {
            const char *a = g_pt_f[i].name, *b = path; while (*a && *a == *b) { a++; b++; }
            if (!*a && !*b && g_pt_f[i].count) { g_pt_on = 1; g_pt_idx = i; break; }
        }
        return 0;
    }
    g_ss_buf = ss_read(path, &n);
    if (!g_ss_buf && kind == 3) { mslog("music playlist from the game archive (no loose file)", 0); return 0; }
    if (!g_ss_buf) { mslog("loose script missing, the engine will report it", 0); return 0; }
    if (kind == 3) mslog("music playlist from the game folder", (int)n);
    g_ss_name[0] = '@'; for (i = 0; path[i] && i < 296; i++) g_ss_name[i + 1] = path[i]; g_ss_name[i + 1] = 0;
    g_ss_size = n; mslog(path, (int)n);
    return g_ss_buf;
}
void ss_done(void) { if (g_ss_buf) { p_vf(g_ss_buf, 0, 0x8000); g_ss_buf = 0; } }

/* replaces the engine's chunk reader (0x5dc180) in luaL_loadfile: lua_load(L, reader, ud, name) -> reader(L, ud, &size) returns the next piece of text */
typedef const char *(*rd_fn)(void *, void *, u32 *);
static rd_fn g_rd_orig = (rd_fn)0x5dc180;
const char *ss_reader(void *L, void *ud, u32 *size) {
    u32 total = 0, got, i, k; const char *p; u32 il; int rc;
    if (!g_pt_on) return g_rd_orig(L, ud, size);
    if (g_pt_state) { *size = 0; return 0; }
    g_pt_state = 1;
    if (!g_pt_raw) { g_pt_raw = (u8 *)VirtualAlloc(0, g_pt_cap, 0x3000, 4); g_pt_out = (u8 *)VirtualAlloc(0, g_pt_cap, 0x3000, 4); }
    if (!g_pt_raw || !g_pt_out) { g_pt_on = 0; g_pt_state = 0; return g_rd_orig(L, ud, size); }
    for (;;) {                                   /* drain the original text (the engine hands it out in 512 byte pieces) */
        got = 0; p = g_rd_orig(L, ud, &got);
        if (!p || !got) break;
        if (total + got + 1 > g_pt_cap) break;
        for (i = 0; i < got; i++) { char c = p[i]; if (c != '\r') g_pt_raw[total++] = (u8)c; }
    }
    if (total && g_pt_raw[total - 1] != '\n') g_pt_raw[total++] = '\n';
    il = total; k = 0;
    rc = pt_apply(&g_pt_f[g_pt_idx], g_pt_raw, il, g_pt_out, g_pt_cap);
    if (rc < 0) { mslog("patch NOT applied, the original script is used:", 0); mslog(g_pt_f[g_pt_idx].name, g_pt_f[g_pt_idx].count); *size = il; return (const char *)g_pt_raw; }
    mslog(g_pt_f[g_pt_idx].name, rc); (void)k;    /* "<script> <length of the patched text>" */
    *size = (u32)rc; return (const char *)g_pt_out;
}

static void *g_pdc, *g_pbmp; static u32 *g_pbits; static int g_pw, g_ph;
/* background: the picture (cover-scaled, bilinear) or a built-in dark gradient, both darkened with a vignette */
static void ms_bg_fill(u32 *dst, int W, int H, const u32 *img, int iw, int ih) {
    int x, y, sw = 0, sh = 0, ox = 0, oy = 0, xs = 0, ys = 0, sd = H / 14 + 1;
    static int vxa[8200];
    if (W > 8192) return;
    for (x = 0; x < W; x++) vxa[x] = x * 512 / W - 256;           /* per column, computed once */
    if (img) {
        if (iw * H > ih * W) { sh = ih; sw = ih * W / H; } else { sw = iw; sh = iw * H / W; }
        if (sw < 1) sw = 1;
        if (sh < 1) sh = 1;
        ox = (iw - sw) / 2; oy = (ih - sh) / 2; xs = (sw << 16) / W; ys = (sh << 16) / H;
    }
    for (y = 0; y < H; y++) {
        int vy = y * 512 / H - 256, fy = 0, iy = 0, wy = 0, iy2 = 0, stripe = 0, gy = y * 256 / H, gyy = (y * 512 / H - 360) * (y * 512 / H - 360), sidx = y / sd, sc = y - (y / sd) * sd;
        if (img) { fy = (oy << 16) + y * ys + (ys >> 1) - 32768; if (fy < 0) fy = 0; iy = fy >> 16; wy = (fy >> 8) & 255; if (iy > ih - 1) iy = ih - 1; iy2 = iy + 1 < ih ? iy + 1 : iy; }
        for (x = 0; x < W; x++) {
            int vx = vxa[x], v = (vx * vx + vy * vy) >> 8, k, r, g, b;
            if (img) {
                int fx = (ox << 16) + x * xs + (xs >> 1) - 32768, ix, wx, ix2; u32 p00, p10, p01, p11;
                if (fx < 0) fx = 0;
                ix = fx >> 16; wx = (fx >> 8) & 255; if (ix > iw - 1) ix = iw - 1; ix2 = ix + 1 < iw ? ix + 1 : ix;
                p00 = img[iy * iw + ix]; p10 = img[iy * iw + ix2]; p01 = img[iy2 * iw + ix]; p11 = img[iy2 * iw + ix2];
#define BL(sh_) (((((p00 >> sh_) & 255) * (256 - wx) + ((p10 >> sh_) & 255) * wx) * (256 - wy) + (((p01 >> sh_) & 255) * (256 - wx) + ((p11 >> sh_) & 255) * wx) * wy) >> 16)
                b = BL(0); g = BL(8); r = BL(16);
#undef BL
                k = 150 - ((v * 80) >> 9);              /* picture: 59% brightness in the middle, 27% in the corners */
            } else {
                int gd = (vx * vx + gyy) >> 8, glow = gd < 380 ? ((380 - gd) * 47) >> 8 : 0;
                stripe = (sidx & 1) ? 5 : 0;
                if (++sc >= sd) { sc = 0; sidx++; }
                r = 22 + gy * 20 / 256 + glow + stripe; g = 26 + gy * 8 / 256 + glow * 2 / 5 + stripe; b = 40 - gy * 20 / 256 + stripe;
                k = 256 - ((v * 110) >> 9);
            }
            r = r * k >> 8; g = g * k >> 8; b = b * k >> 8;
            if (r > 255) r = 255;
            if (g > 255) g = 255;
            if (b > 255) b = 255;
            dst[y * W + x] = 0xFF000000u | (r << 16) | (g << 8) | b;
        }
    }
}
static void ms_text(void *dc, const char *t, int *r, int fh, u32 col, int weight, const char *face) {
    void *f = CreateFontA(-fh, 0, 0, 0, weight, 0, 0, 0, 1, 0, 0, 4, 0, face), *of;
    if (!f) return;
    of = SelectObject(dc, f); SetTextColor(dc, col); DrawTextA(dc, t, -1, r, 0x25 /* center, vcenter, single line */);
    SelectObject(dc, of); DeleteObject(f);
}
static void ms_rect(void *dc, int l, int t, int r_, int b_, u32 col) {
    int r[4]; void *b = CreateSolidBrush(col);
    r[0] = l; r[1] = t; r[2] = r_; r[3] = b_; FillRect(dc, r, b); DeleteObject(b);
}
/* the "choose car" card with the two buttons (gamepad Y / keyboard C) */
static void ms_card(void *dc, int W, int H) {
    int cx0 = W * 27 / 100, cx1 = W * 73 / 100, cy0 = H * 33 / 100, cy1 = H * 73 / 100, x, y, r[4], bw = H / 270 + 1, s = H / 11, ccy, lx = W * 38 / 100, rx = W * 62 / 100;
    void *b, *pen, *oldb, *oldp;
    for (y = cy0; y < cy1; y++) for (x = cx0; x < cx1; x++) {          /* glass: darken the card area */
        u32 p = g_pbits[y * W + x];
        g_pbits[y * W + x] = 0xFF000000u | ((((p >> 16) & 255) * 70 >> 8) << 16) | ((((p >> 8) & 255) * 70 >> 8) << 8) | ((p & 255) * 70 >> 8);
    }
    SetBkMode(dc, 1);
    ms_rect(dc, cx0, cy0, cx1, cy0 + H / 70, 0x000A8CFF);              /* orange top bar */
    ms_rect(dc, cx0, cy0, cx0 + bw, cy1, 0x000A8CFF); ms_rect(dc, cx1 - bw, cy0, cx1, cy1, 0x000A8CFF); ms_rect(dc, cx0, cy1 - bw, cx1, cy1, 0x000A8CFF);
    r[0] = 0; r[1] = H * 9 / 100 + H / 150; r[2] = W; r[3] = H * 29 / 100 + H / 150;
    ms_text(dc, "PLAYER 2", r, H / 8, 0x00000000, 400, "Impact");       /* shadow */
    r[1] -= H / 150; r[3] -= H / 150; ms_text(dc, "PLAYER 2", r, H / 8, 0x00FFFFFF, 400, "Impact");
    r[0] = cx0; r[1] = cy0 + H * 5 / 100; r[2] = cx1; r[3] = cy0 + H * 15 / 100;
    ms_text(dc, "CHOOSE YOUR CAR", r, H / 13, 0x00FFFFFF, 400, "Impact");
    r[1] = cy0 + H * 15 / 100; r[3] = cy0 + H * 20 / 100;
    ms_text(dc, "PRESS A BUTTON TO OPEN THE CAR SELECTION", r, H / 38, 0x00D8D8D8, 400, "Arial");
    ccy = cy0 + H * 29 / 100;
    pen = p_gso(8 /* NULL_PEN */); oldp = SelectObject(dc, pen);
    b = CreateSolidBrush(0x0000C8FF); oldb = SelectObject(dc, b);       /* yellow "Y" button */
    p_ell(dc, lx - s / 2, ccy - s / 2, lx + s / 2, ccy + s / 2);
    SelectObject(dc, oldb); DeleteObject(b);
    r[0] = lx - s / 2; r[1] = ccy - s / 2; r[2] = lx + s / 2; r[3] = ccy + s / 2; ms_text(dc, "Y", r, s * 7 / 10, 0x00101010, 700, "Arial");
    b = CreateSolidBrush(0x00E6E6E6); oldb = SelectObject(dc, b);       /* keyboard key "C" */
    p_rr(dc, rx - s * 6 / 10, ccy - s / 2, rx + s * 6 / 10, ccy + s / 2, s / 4, s / 4);
    SelectObject(dc, oldb); DeleteObject(b); SelectObject(dc, oldp);
    r[0] = rx - s * 6 / 10; r[1] = ccy - s / 2; r[2] = rx + s * 6 / 10; r[3] = ccy + s / 2; ms_text(dc, "C", r, s * 7 / 10, 0x00101010, 700, "Arial");
    r[0] = lx - W / 10; r[1] = ccy + s / 2 + H / 100; r[2] = lx + W / 10; r[3] = ccy + s / 2 + H * 5 / 100; ms_text(dc, "GAMEPAD", r, H / 40, 0x00D8D8D8, 700, "Arial");
    r[0] = rx - W / 10; r[2] = rx + W / 10; ms_text(dc, "KEYBOARD", r, H / 40, 0x00D8D8D8, 700, "Arial");
    r[0] = lx; r[1] = ccy - s / 2; r[2] = rx; r[3] = ccy + s / 2; ms_text(dc, "OR", r, H / 34, 0x00B0B0B0, 700, "Arial");
    r[0] = 0; r[1] = H * 88 / 100; r[2] = W; r[3] = H * 93 / 100;
    ms_text(dc, "TRACK AND GAME MODE ARE CHOSEN BY PLAYER 1", r, H / 42, 0x00B0B0B0, 400, "Arial");
}
static void ms_panel_build(void) {
    int W = g_ms_mw, H = g_ms_mh, bi[11], iw = 0, ih = 0; void *bits = 0; u32 *img;
    if (!ms_api() || W < 64 || H < 64) return;
    if (g_pdc && (g_pw != W || g_ph != H)) { DeleteObject(g_pbmp); p_deldc(g_pdc); g_pdc = 0; g_pbmp = 0; }
    if (g_pdc) return;
    memset(bi, 0, sizeof bi); bi[0] = 40; bi[1] = W; bi[2] = -H; bi[3] = 1 | (32 << 16);
    g_pdc = p_cdc(0); if (!g_pdc) return;
    g_pbmp = p_dibs(g_pdc, bi, 0, &bits, 0, 0);
    if (!g_pbmp || !bits) { p_deldc(g_pdc); g_pdc = 0; g_pbmp = 0; mslog("idle screen: CreateDIBSection failed", 0); return; }
    SelectObject(g_pdc, g_pbmp); g_pbits = (u32 *)bits; g_pw = W; g_ph = H;
    img = ms_load_bg(&iw, &ih);
    ms_bg_fill(g_pbits, W, H, img, iw, ih);
    if (img) p_vf(img, 0, 0x8000);
    ms_card(g_pdc, W, H);
    mslog("idle screen built, width", W);
}
static void ms_panel(void) {
    void *dc;
    if (!g_ms_hwnd) return;
    ms_panel_build();
    if (!g_pdc) return;
    dc = GetDC(g_ms_hwnd); if (!dc) return;
    p_bitblt(dc, 0, 0, g_pw, g_ph, g_pdc, 0, 0, 0xCC0020);
    ReleaseDC(g_ms_hwnd, dc);
}
/* monitor 1 while player 2 chooses his car: a banner over the frozen lobby frame */
static void ms_banner(const char *text) {
    int W = (int)g_bbw, H = (int)g_bbh, r[4]; void *dc;
    if (!g_game_hwnd || W < 64 || H < 64) return;
    dc = GetDC(g_game_hwnd); if (!dc) return;
    SetBkMode(dc, 1);
    ms_rect(dc, W * 25 / 100, H * 3 / 100, W * 75 / 100, H * 12 / 100, 0x00181818);
    ms_rect(dc, W * 25 / 100, H * 11 / 100, W * 75 / 100, H * 12 / 100, 0x000A8CFF);
    r[0] = W * 25 / 100; r[1] = H * 3 / 100; r[2] = W * 75 / 100; r[3] = H * 11 / 100;
    ms_text(dc, text, r, H / 20, 0x00FFFFFF, 700, "Arial");
    ReleaseDC(g_game_hwnd, dc);
}
/* at Present: player 2's finished image -> 2nd window (read back one frame late so the GPU does not stall) */
static void ms_present(void) {
    u32 cur = g_ms_cur, prev = cur ^ 1; u32 lr[2]; int bmi[11]; void *dc; const u8 *src; u32 y, pitch, srct, srcs;
    int race = g_ms_act && g_ms_fseen;
    g_ms_fseen = 0; g_ms_skip = 0;
    if (g_ms_mode && g_ms_menu && !race) {
        g_ms_act = 0;
        if (g_ms_menu == 1 || g_ms_menu == 3) {       /* only the "choose car" card on the 2nd monitor (v38 lobby) */
            static int pc;
            if (!g_dev || !ms_win()) return;
            if (!g_ms_vis) { ShowWindow(g_ms_hwnd, 4); g_ms_vis = 1; g_ms_pm = 0; mslog("menu panel on", 1); }
            if (!g_ms_pm || ++pc >= 90) { pc = 0; g_ms_pm = 1; ms_panel(); }   /* repaint now and then: nothing else draws into this window */
            return;
        }
        g_ms_pm = 0;
        /* menu mirror (player 2 is choosing his car): the finished menu frame is shown on the 2nd monitor */
        if (!g_dev || !g_dev_orig || !ms_win() || !ms_res()) { static int fl; if (!fl++) { mslog("menu mirror: cannot start, status", g_ms_status); mslog("  windowed", g_windowed); } return; }
        if (!g_ms_vis) { ShowWindow(g_ms_hwnd, 4); g_ms_vis = 1; mslog("menu mirror on", 1); }
        srcs = g_ms_bbp;
        g_ms_skip = 1;      /* monitor 1 keeps the last lobby frame (the real Present is skipped) */
        if (g_ms_menu == 5) g_ms_skip = 0;     /* v40: lobby / car selection of a monitor-1 player: the menu on both monitors */
        else { static int bc; static char t[] = "PLAYER 2 IS CHOOSING A CAR"; t[7] = (char)('1' + (g_lin == 2 ? g_lin_p : 1)); if (!(bc++ % 45)) ms_banner(t); }
    } else {
        if (!g_ms_act || !g_ms_hwnd || !g_ms_have) return;
        srcs = g_ms_rt2;
    }
    ((STD int (*)(u32, u32, const u32 *, u32, const u32 *, u32))g_dev_orig[34])(g_dev, srcs, 0, g_ms_tex1, 0, 0);   /* resolve MSAA */
    if (g_ms_sc) {
        u32 sb = 0;
        if (((STD int (*)(u32, u32, u32, u32 *))(*(u32 **)g_ms_sc)[5])(g_ms_sc, 0, 0, &sb) >= 0 && sb) {
            ((STD int (*)(u32, u32, const u32 *, u32, const u32 *, u32))g_dev_orig[34])(g_dev, g_ms_tex1, 0, sb, 0, (g_ms_w == (u32)g_ms_mw && g_ms_h == (u32)g_ms_mh) ? 0 : 2);
            REL(sb);
            ((STD int (*)(u32, u32, u32, u32, u32, u32))(*(u32 **)g_ms_sc)[3])(g_ms_sc, 0, 0, 0, 0, 0);
        }
        return;
    }
    srct = g_ms_tex1;
    if (g_ms_tex2) { ((STD int (*)(u32, u32, const u32 *, u32, const u32 *, u32))g_dev_orig[34])(g_dev, g_ms_tex1, 0, g_ms_tex2, 0, 2); srct = g_ms_tex2; }   /* GPU downscale (linear) */
    ((STD int (*)(u32, u32, u32))g_dev_orig[32])(g_dev, srct, g_ms_sys[cur]);
    g_ms_cur = prev;
    if (!(g_ms_have & 2)) { g_ms_have |= 2; return; }   /* first frame: nothing to show yet */
    lr[0] = 0; lr[1] = 0;
    if (((STD int (*)(u32, u32 *, const void *, u32))(*(u32 **)g_ms_sys[prev])[13])(g_ms_sys[prev], lr, 0, 0x10 /* READONLY */) < 0) return;
    pitch = lr[0]; src = (const u8 *)lr[1];
    if (pitch != g_ms_rw * 4) { for (y = 0; y < g_ms_rh; y++) memcpy(g_ms_buf + y * g_ms_rw * 4, src + y * pitch, g_ms_rw * 4); src = g_ms_buf; }
    memset(bmi, 0, sizeof bmi);
    bmi[0] = 40; bmi[1] = g_ms_rw; bmi[2] = -(int)g_ms_rh; bmi[3] = 1 | (32 << 16);
    dc = GetDC(g_ms_hwnd);
    if (dc) { StretchDIBits(dc, 0, 0, g_ms_mw, g_ms_mh, 0, 0, g_ms_rw, g_ms_rh, src, bmi, 0, 0xCC0020); ReleaseDC(g_ms_hwnd, dc); }
    ((STD int (*)(u32))(*(u32 **)g_ms_sys[prev])[14])(g_ms_sys[prev]);
}
static STD int h_Reset(u32 d, u32 *pp) {
    int r;
    ms_free();
    q_free();
    pfx_out(); pfx_free();
    ms_force_windowed(pp);
    r = ((STD int (*)(u32, u32 *))g_dev_orig[16])(d, pp);
    if (r >= 0 && pp && pp[0] && pp[1]) { g_bbw = pp[0]; g_bbh = pp[1]; if (pp[2]) g_bbfmt = pp[2]; g_windowed = pp[8] ? 1 : 0; ms_fit_game_window(); }
    mslog("device Reset result", r);
    return r;
}


/* Input device of a splitscreen player at car creation (called from s_dev_b). Device indices: 0 = keyboard, 1 = XInput pad 1, xidx = XInput pad 2.
 * Two pads connected: P1 = pad 1, P2 = pad 2 (as before). Exactly one pad connected: P1 = keyboard, P2 = that pad.
 * No pad: both fall back to the keyboard (P2 then gets the second key set), as before. */
extern u32 xidx;
typedef int (__attribute__((thiscall)) *tc_t)(u32);
static int dev_ok(u32 idx) {
    u32 m = *(u32 *)0x9299028, d;
    if (!m || idx > 3) return 0;
    d = *(u32 *)(m + idx * 4 + 0x1c);
    if (!d || *(u32 *)(d + 4) != 5) return 0;
    return ((tc_t)(*(u32 **)d)[6])(d) != 0;
}
int ms_devpick(int slot) {
    int p1 = dev_ok(1), p2 = xidx ? dev_ok(xidx) : 0, r, pad = p1 ? 1 : (int)xidx;
    if (p1 && p2) r = slot == 0 ? 1 : (int)xidx;
    else if (p1 || p2) r = slot == 0 ? 0 : pad;
    else r = slot == 0 ? 1 : (xidx ? (int)xidx : 2);
    mslog("device pick: slot", slot); mslog("  pad1 connected", p1); mslog("  pad2 connected", p2); mslog("  -> device index", r);
    return r;
}

/* Lua Input.GetP2Button(): 1 once per press of player 2's "choose my car" button in the lobby:
 * gamepad Y of player 2's pad (XInput user 1 when two pads are connected, else user 0) or the keyboard key C (only while the game window has focus). */
extern STD void *GetForegroundWindow(void);
typedef STD u32 (*fnXGS)(u32, void *);
int ms_p2_press(void) {
    static fnXGS xgs; static int tried, prev; int now = 0;
    { static int lg; if (!lg++) mslog("Lua GetP2Button first poll, mode", g_ms_mode); }
    if (!g_ms_mode) { prev = 0; return 0; }
    if (!tried) {
        void *h; tried = 1;
        h = LoadLibraryA("xinput1_4.dll"); if (!h) h = LoadLibraryA("xinput1_3.dll"); if (!h) h = LoadLibraryA("xinput9_1_0.dll");
        if (h) xgs = (fnXGS)GetProcAddress(h, "XInputGetState");
    }
    { int p1 = dev_ok(1), p2 = xidx ? dev_ok(xidx) : 0; g_ms_p2user = (p1 || p2) ? (p2 ? 1 : 0) : -1; }
    if (xgs) {
        int p1 = dev_ok(1), p2 = xidx ? dev_ok(xidx) : 0;
        if (p1 || p2) { u8 st[16]; memset(st, 0, sizeof st); if (xgs(p2 ? 1 : 0, st) == 0 && (*(u16 *)(st + 4) & 0x8000)) now = 1; }
    }
    if (g_game_hwnd && GetForegroundWindow() == g_game_hwnd && (GetAsyncKeyState('C') & 0x8000)) now = 1;
    { int r = now && !prev; prev = now; return r; }
}

/* v39: Lua Input.GetDisplayKey(): 1 or 2 once per press of the key 1 / 2 (also numpad 1 / 2) while the game window has focus, else 0 */
int ms_display_key(void) {
    static int prev; int now = 0, r;
    if (g_game_hwnd && GetForegroundWindow() == g_game_hwnd) {
        if ((GetAsyncKeyState('1') & 0x8000) || (GetAsyncKeyState(0x61) & 0x8000)) now = 1;
        else if ((GetAsyncKeyState('2') & 0x8000) || (GetAsyncKeyState(0x62) & 0x8000)) now = 2;
    }
    r = now && now != prev ? now : 0; prev = now; return r;
}
/* ================================================================================================================
 * v40: up to 4 players. Devices are claimed in the lobby ("+name": the controller that pressed it belongs to that player).
 * Device codes: -1 none, 0 keyboard, 100 keyboard 2 (KB2, player 2's keys), 1..4 = XInput user 0..3.
 * The input manager of the game ([0x9299028], at most 4 devices: keyboard, XInput user 0, our XInput user 1, ...) has no room for 4 pads, so
 * the pads of XInput users 2 and 3 are hidden controller objects outside the manager (like KB2), made by mk_pad and polled by s_poll
 * at the end of the manager's poll loop 0x5AAB00.
 * ================================================================================================================ */
extern u32 g_kb2;
u32 g_hpad[2];                          /* hidden XInput controllers of users 2 and 3 (payload.s mk_pad), 0 = not made */
void mk_pad(int user);
static int g_claim[4] = {-1, -1, -1, -1};
volatile int g_lin, g_lin_p;            /* lobby input: 0 off, 1 lobby (pads of users 2/3 also drive the menu), 2 car selection of player g_lin_p */
static int claims_on(void) { int i; for (i = 0; i < 4; i++) if (g_claim[i] >= 0) return 1; return 0; }
static void mk_pads(void) {
    if (!g_hpad[0]) { mk_pad(2); mslog("hidden pad XInput user 2", g_hpad[0] ? 1 : 0); }
    if (!g_hpad[1]) { mk_pad(3); mslog("hidden pad XInput user 3", g_hpad[1] ? 1 : 0); }
}
/* controller object of XInput user u: a pad of the manager with that user (+0xA04 = XInput user index), else our hidden pads */
static u32 pad_obj(int u) {
    u32 m = *(u32 *)0x9299028; int i, cnt;
    if (m) { cnt = (int)*(u32 *)(m + 4); for (i = 0; i < 4 && i < cnt; i++) { u32 d = *(u32 *)(m + 0x1c + i * 4); if (d && *(u32 *)(d + 4) == 5 && *(int *)(d + 0xA04) == u) return d; } }
    if (u == 2 || u == 3) return g_hpad[u - 2];
    return 0;
}
/* the device object claimed by player slot (0..3), 0 = none */
u32 claim_dev(int slot) {
    u32 m = *(u32 *)0x9299028; int c;
    if (slot < 0 || slot > 3) return 0;
    c = g_claim[slot];
    if (c == 0) return m ? *(u32 *)(m + 0x1c) : 0;
    if (c == 100) return g_kb2;
    if (c >= 1 && c <= 4) return pad_obj(c - 1);
    return 0;
}
/* s_cre (car creation, 0x4697F3): device of the player of this slot when the lobby has claims, else 0 (the old choice stays) */
u32 cre_dev(int slot) {
    u32 d = claims_on() ? claim_dev(slot) : 0;
    if (claims_on()) { mslog("car creation: slot", slot); mslog("  claimed device code", slot >= 0 && slot < 4 ? g_claim[slot] : -9); mslog("  object found", d ? 1 : 0); }
    return d;
}
/* s_join (the "press a button" screen before the race, 0x46C010): with claims the first press binds every player to the device he claimed
 * in the lobby and completes the screen ([ctx+0x2834] = number of players - 1, the caller adds 1). Returns 1 when done. */
int join_claims(u32 ctx) {
    u32 v = *(u32 *)(ctx + 0x2820), *b, *e, m = *(u32 *)0x9299028; int n, i;
    if (!v || !claims_on()) return 0;
    b = *(u32 **)(v + 0x20); e = *(u32 **)(v + 0x24); n = (int)(e - b);
    if (n < 1 || n > 4) return 0;
    for (i = 0; i < n; i++) { u32 d = claim_dev(i); if (!d && m) d = *(u32 *)(m + 0x1c); if (b[i] && d) *(u32 *)(b[i] + 0x284) = d; }
    *(int *)(ctx + 0x2834) = n - 1;
    mslog("start screen: players bound to their lobby devices", n);
    return 1;
}

/* ---- Lua setters ---- */
/* Input.SetPlayers(n, monitor of player 3): players of the split screen race (2..4) */
void ms_set_players(int n, int mon) {
    if (n < 2) n = 2;
    if (n > 4) n = 4;
    g_np = n; g_monmask = (mon & 0xE) ? (mon & 0xE) : 2;
    if (n >= 3) mk_pads();
    mslog("Lua SetPlayers", n); mslog("  on monitor 2 (bits)", g_monmask);
}
/* Input.SetClaim(player 0..3, device code) */
void ms_set_claim(int p, int code) {
    if (p < 0 || p > 3) return;
    if (code != 0 && code != 100 && (code < 1 || code > 4)) code = -1;
    g_claim[p] = code; mslog("Lua SetClaim, player", p + 1); mslog("  device code", code);
}
/* Input.SetLobbyInput(mode, player): 0 off, 1 lobby, 2 car selection of the player (0..3) */
void ms_set_lin(int mode, int p) {
    g_lin = mode < 0 || mode > 2 ? 0 : mode; g_lin_p = p < 0 || p > 3 ? 0 : p;
    if (g_lin) mk_pads();
    { static int last = -1; if (last != g_lin * 8 + g_lin_p) { last = g_lin * 8 + g_lin_p; mslog("Lua SetLobbyInput", g_lin); mslog("  player", g_lin_p + 1); } }
}

/* v43: driver of players 3 and 4 = the driver of a bot that is not in the race any more (Lua reads CharacterType / CharacterSkinId of
 * that AI profile and passes them with Input.SetDriverLook(slot, type * 256 + skin)). Applied by s_drv (0x4696BC) where the game gives a human
 * player his driver: [player+0x2A4] = slot CharType (+0x34), [player+0x2A8] = 1. */
static int g_drv[4] = {-1, -1, -1, -1};
void ms_set_drv(int slot, int v) { if (slot >= 0 && slot < 4) { g_drv[slot] = v; mslog("Lua SetDriverLook, slot", slot); mslog("  type*256+skin", v); } }
/* v45: the driver is read in d3d9.dll exactly as the game reads an AI profile (0x409440): property database [0x84664C] (else [0x846648]),
 * vtable[0]("FlatOut2.Profiles", 1) loads the table (released again with vtable+0xD4 of the returned object), vtable[1](path, descriptors, 1, 0)
 * reads "FlatOut2.Profiles.Profile[n].Class[c]" with descriptors {name, 0x406 = int, address} ended by a 0 name. n = the profile of the bot
 * that is left out (player 3: 9, player 4: 8; these profiles are used by the game itself with 2 players), c = the class the game would use for
 * a bot of this race ([ctx+0x4BC] - 1, at least 0). Looks of players 3/4 are cached per race setup. DriverLooks=0 switches it off. */
int ms_lobby_state(int k);
typedef int (__attribute__((thiscall)) *f_dbload)(u32, const char *, int);
typedef int (__attribute__((thiscall)) *f_dbread)(u32, const char *, void *, int, int);
typedef int (__attribute__((thiscall)) *f_rel)(u32);
static int drv_read(int prof, int cls, int *ct, int *sk) {
    u32 db = *(u32 *)0x84664C, tab; char path[96]; int i = 0, v; struct { const char *n; u32 t; void *p; } d[3];
    const char *a = "FlatOut2.Profiles.Profile[";
    if (!db) db = *(u32 *)0x846648;
    if (!db || prof < 0 || prof > 10 || cls < 0 || cls > 9) return 0;
    while (*a) path[i++] = *a++;
    if (prof >= 10) path[i++] = '1';
    path[i++] = (char)('0' + prof % 10);
    a = "].Class["; while (*a) path[i++] = *a++;
    path[i++] = (char)('0' + cls); path[i++] = ']'; path[i] = 0;
    *ct = -1; *sk = 1;
    d[0].n = "CharacterType"; d[0].t = 0x406; d[0].p = ct;
    d[1].n = "CharacterSkinId"; d[1].t = 0x406; d[1].p = sk;
    d[2].n = 0; d[2].t = 0; d[2].p = 0;
    tab = (u32)((f_dbload)(*(u32 **)db)[0])(db, "FlatOut2.Profiles", 1);
    mslog("driver profile read, profile", prof); mslog("  class", cls);
    ((f_dbread)(*(u32 **)db)[1])(db, path, d, 1, 0);
    if (tab) ((f_rel)(*(u32 **)tab)[0xD4 / 4])(tab);
    v = *ct >= 0;
    mslog("  character type", *ct); mslog("  skin", *sk);
    return v;
}
void drv_fix(u32 player, u32 ctx, u32 chp) {
    int off = (int)(chp - ctx) - 0xB1C, k, ct, sk, cls;
    if (!player || !ctx || off < 0 || off % 0x50) return;
    k = off / 0x50;
    if (k < 2 || k > 3 || *(u32 *)(ctx + 0x4B0) != 9 || k >= g_np) return;
    if (ms_lobby_state(6) != 1) return;
    cls = *(int *)(ctx + 0x4BC) > 0 ? *(int *)(ctx + 0x4BC) - 1 : 0;
    if (!drv_read(11 - k, cls, &ct, &sk)) return;
    g_drv[k] = ct * 256 + (sk & 255);
    *(int *)(player + 0x2A4) = g_drv[k] >> 8; *(int *)(player + 0x2A8) = g_drv[k] & 255;
    { static int lg; if (lg++ < 4) { mslog("driver look of player", k + 1); mslog("  character type", g_drv[k] >> 8); mslog("  skin", g_drv[k] & 255); } }
}
int ms_lobby_state(int k);
/* v42: Input.GetLobbyState(k): 0 = players, 1 = monitor of player 3, 2..5 = device code of player 1..4. The game reloads all scripts when it
 * returns from a race to the menus, so the lobby reads its players and controllers back from here. */
int ms_lobby_state(int k) {
    if (k == 0) return g_np;
    if (k == 1) return g_monmask;
    if (k >= 2 && k <= 5) return g_claim[k - 2];
    if (k == 6) {   /* v44: DriverLooks in multiscreen.ini (1 = players 3/4 get the drivers of the bots that are left out, 0 = off) */
        static int dl = -1;
        if (dl < 0) { dl = GetPrivateProfileIntA("multiscreen", "DriverLooks", 1, ".\\multiscreen.ini"); mslog("DriverLooks", dl); }
        return dl;
    }
    return -1;
}
/* ---- which controller pressed "confirm" (Enter / pad A or Start): Lua Input.GetConfirmDevice() -> 0 keyboard, 1..4 pad (user + 1), -1 none ---- */
static fnXGS g_cxgs; static int g_ctried, g_cdown[5]; static u32 g_cedge[5], g_cframe;
static u32 g_xgs_real;
static void cf_poll(void) {
    int s;
    if (!g_ctried) {
        void *h; g_ctried = 1;
        h = LoadLibraryA("xinput1_3.dll"); if (!h) h = LoadLibraryA("xinput1_4.dll"); if (!h) h = LoadLibraryA("xinput9_1_0.dll");
        if (h) g_cxgs = (fnXGS)GetProcAddress(h, "XInputGetState");
    }
    for (s = 0; s < 5; s++) {
        int down = 0;
        if (s == 0) down = g_game_hwnd && GetForegroundWindow() == g_game_hwnd && (GetAsyncKeyState(0x0D) & 0x8000) ? 1 : 0;
        else if (g_cxgs) { u8 st[16]; memset(st, 0, sizeof st); if (g_cxgs((u32)(s - 1), st) == 0 && (*(u16 *)(st + 4) & 0x1010)) down = 1; }
        if (down && !g_cdown[s]) g_cedge[s] = g_cframe ? g_cframe : 1;
        g_cdown[s] = down;
    }
}
static void cf_tick(void) { g_cframe++; cf_poll(); }
int ms_confirm_dev(void) {
    int s, best = -1; u32 bf = 0;
    cf_poll();
    for (s = 0; s < 5; s++) if (g_cdown[s] && g_cedge[s] && (best < 0 || g_cedge[s] >= bf)) { best = s; bf = g_cedge[s]; }
    if (best < 0) for (s = 0; s < 5; s++) if (g_cedge[s] && g_cframe - g_cedge[s] < 30 && (best < 0 || g_cedge[s] >= bf)) { best = s; bf = g_cedge[s]; }
    mslog("Lua GetConfirmDevice ->", best);
    return best;
}

/* ---- player slots 2 and 3 (ctx = [0x9298FAC]; slots of 0x50 bytes from ctx+0xAE8: name wchar[16] at +0, car +0x20, skin +0x24, type +0x2C
 * (1 = local human), +0x34). The slot builder 0x469290 clears all slots and fills only slots 0 and 1 in split screen. p_save (s_car_save,
 * before the clearing) keeps what Lua wrote for slots 2/3 (PlayerInfo[2], [3]); p_slots (s_bots_a, after the builder) makes them copies of
 * slot 1 (a local human) with their own car, skin and name and returns the number of humans (2..4). ---- */
static u32 g_pcar[4], g_pskin[4]; static u16 g_pname[4][16]; static int g_pnamed[4];
static int nm_ok(const u16 *n) { int i; for (i = 0; i < 16; i++) { if (!n[i]) return i > 0; if (n[i] < 0x20) return 0; } return 0; }
void p3_save(u32 ctx) {
    int k, i;
    for (k = 2; k < 4; k++) {
        u8 *sl = (u8 *)(ctx + 0xAE8 + 0x50 * k); const u16 *n = (const u16 *)sl;
        g_pcar[k] = *(u32 *)(sl + 0x20); g_pskin[k] = *(u32 *)(sl + 0x24);
        g_pnamed[k] = nm_ok(n); if (g_pnamed[k]) for (i = 0; i < 16; i++) g_pname[k][i] = n[i];
    }
}
int p3_slot(u32 ctx) {
    u8 *s1 = (u8 *)(ctx + 0xB38); int k, i, n = g_np;
    if (n < 3 || *(u32 *)(ctx + 0x4B0) != 9) return 2;
    if (*(u32 *)(s1 + 0x2C) != 1) { mslog("players 3/4: slot 1 is not a local human, not added", *(int *)(s1 + 0x2C)); return 2; }
    for (k = 2; k < n; k++) {
        u8 *sk = (u8 *)(ctx + 0xAE8 + 0x50 * k);
        if (*(u32 *)(sk + 0x2C) != 0) { mslog("player slot not empty, not added", k + 1); return k; }
        for (i = 0; i < 0x50; i++) sk[i] = s1[i];
        *(u32 *)(sk + 0x20) = g_pcar[k]; *(u32 *)(sk + 0x24) = g_pskin[k] ? g_pskin[k] : 1;
        if (g_pnamed[k]) for (i = 0; i < 16; i++) ((u16 *)sk)[i] = g_pname[k][i];
        { static int lg; if (lg++ < 6) { mslog("player slot added", k + 1); mslog("  car", (int)g_pcar[k]); } }
    }
    return n;
}

/* ---- one screen, 3-4 players: resources and composition of the quarters ---- */
static void q_free(void) {
    int i;
    for (i = 0; i < 3; i++) if (g_q_rt[i]) { REL(g_q_rt[i]); g_q_rt[i] = 0; }
    if (g_q_ts) { REL(g_q_ts); g_q_ts = 0; }
    if (g_q_tex) { REL(g_q_tex); g_q_tex = 0; }
    if (g_q_sb) { REL(g_q_sb); g_q_sb = 0; }
    g_q_have = 0;
}
static int q_res(void) {
    u32 bb, d[16]; int i, r;
    if (g_q_have) return g_q_have > 0;
    g_q_have = -1;
    bb = ms_bb(); if (!bb) return 0;
    for (i = 0; i < 16; i++) d[i] = 0;
    ((STD int (*)(u32, u32 *))(*(u32 **)bb)[12])(bb, d);
    g_ms_bbp = bb; REL(bb);
    g_ms_fmt = d[0]; g_ms_w = d[6]; g_ms_h = d[7];
    for (i = 0; i < 3; i++) {
        r = ((STD int (*)(u32, u32, u32, u32, u32, u32, u32, u32 *, void *))g_dev_orig[28])(g_dev, g_ms_w, g_ms_h, g_ms_fmt, d[4], d[5], 0, &g_q_rt[i], 0);
        if (r < 0) { mslog("quarters: CreateRenderTarget failed", i); q_free(); g_q_have = -1; return 0; }
    }
    r = ((STD int (*)(u32, u32, u32, u32, u32, u32, u32, u32 *, void *))g_dev_orig[23])(g_dev, g_ms_w, g_ms_h, 1, 1 /* RENDERTARGET */, g_ms_fmt, 0 /* DEFAULT */, &g_q_tex, 0);
    if (r < 0 || !g_q_tex) { mslog("quarters: CreateTexture failed", r); q_free(); g_q_have = -1; return 0; }
    if (((STD int (*)(u32, u32, u32 *))(*(u32 **)g_q_tex)[18])(g_q_tex, 0, &g_q_ts) < 0 || !g_q_ts) { mslog("quarters: GetSurfaceLevel failed", 0); q_free(); g_q_have = -1; return 0; }
    mslog("quarters: resources ok, width", g_ms_w); mslog("  height", g_ms_h); mslog("  multisample", d[4]);
    g_q_have = 1;
    return 1;
}
#define DV(i, T) ((T)g_dev_orig[i])
typedef STD int (*f_rs)(u32, u32, u32);
static void q_quad(int x, int y, int w, int h) {
    float v[4][6]; int i;
    float x0 = (float)x - 0.5f, y0 = (float)y - 0.5f, x1 = (float)(x + w) - 0.5f, y1 = (float)(y + h) - 0.5f;
    v[0][0] = x0; v[0][1] = y0; v[0][4] = 0; v[0][5] = 0;
    v[1][0] = x1; v[1][1] = y0; v[1][4] = 1; v[1][5] = 0;
    v[2][0] = x0; v[2][1] = y1; v[2][4] = 0; v[2][5] = 1;
    v[3][0] = x1; v[3][1] = y1; v[3][4] = 1; v[3][5] = 1;
    for (i = 0; i < 4; i++) { v[i][2] = 0.0f; v[i][3] = 1.0f; }
    DV(83, STD int (*)(u32, u32, u32, const void *, u32))(g_dev, 5 /* TRIANGLESTRIP */, 2, v, 24);
}
/* after the HUD of every player (inscene = 1), or at Present if that did not happen (inscene = 0): the whole-screen pictures of the players
 * (P1 = back buffer, P2..P4 = g_q_rt) are scaled into the quarters of the back buffer. The 4th quarter stays black with 3 players. */
static void q_compose(int inscene) {
    u32 lay = *(u32 *)0x715E68, cur = 0; int n = lay ? *(int *)(lay + 0x3C) : 0, k, W = (int)g_ms_w, H = (int)g_ms_h, hw = W / 2, hh = H / 2;
    u32 vp[6];
    if (!g_q_act || g_q_done || g_q_have <= 0 || n < 3 || n > 4) return;
    g_q_done = 1;
    if (!inscene) DV(41, STD int (*)(u32))(g_dev);
    if (!g_q_sb) DV(59, STD int (*)(u32, u32, u32 *))(g_dev, 1 /* D3DSBT_ALL */, &g_q_sb);
    else ((STD int (*)(u32))(*(u32 **)g_q_sb)[4])(g_q_sb);          /* Capture */
    DV(38, STD int (*)(u32, u32, u32 *))(g_dev, 0, &cur);
    DV(65, STD int (*)(u32, u32, u32))(g_dev, 0, 0);
    if (!g_q_w3) DV(34, STD int (*)(u32, u32, const u32 *, u32, const u32 *, u32))(g_dev, g_ms_bbp, 0, g_q_ts, 0, 0);   /* player 1's picture (v62: already in the top half when wide) */
    ms_rt(g_ms_bbp);
    vp[0] = 0; vp[1] = 0; vp[2] = (u32)W; vp[3] = (u32)H; vp[4] = 0; vp[5] = 0x3f800000;
    DV(47, STD int (*)(u32, const u32 *))(g_dev, vp);
    DV(92, STD int (*)(u32, u32))(g_dev, 0); DV(107, STD int (*)(u32, u32))(g_dev, 0);
    DV(89, STD int (*)(u32, u32))(g_dev, 0x104 /* XYZRHW | TEX1 */);
    DV(57, f_rs)(g_dev, 7, 0); DV(57, f_rs)(g_dev, 14, 0); DV(57, f_rs)(g_dev, 27, 0); DV(57, f_rs)(g_dev, 15, 0); DV(57, f_rs)(g_dev, 22, 1);
    DV(57, f_rs)(g_dev, 137, 0); DV(57, f_rs)(g_dev, 28, 0); DV(57, f_rs)(g_dev, 52, 0); DV(57, f_rs)(g_dev, 174, 0); DV(57, f_rs)(g_dev, 168, 0xF);
    DV(57, f_rs)(g_dev, 194, 0); DV(57, f_rs)(g_dev, 8, 3 /* SOLID */);
    DV(67, STD int (*)(u32, u32, u32, u32))(g_dev, 0, 1, 2);  DV(67, STD int (*)(u32, u32, u32, u32))(g_dev, 0, 2, 2);
    DV(67, STD int (*)(u32, u32, u32, u32))(g_dev, 0, 4, 2);  DV(67, STD int (*)(u32, u32, u32, u32))(g_dev, 0, 5, 2);
    DV(67, STD int (*)(u32, u32, u32, u32))(g_dev, 0, 11, 0); DV(67, STD int (*)(u32, u32, u32, u32))(g_dev, 0, 24, 0);
    DV(67, STD int (*)(u32, u32, u32, u32))(g_dev, 1, 1, 1);  DV(67, STD int (*)(u32, u32, u32, u32))(g_dev, 1, 4, 1);
    DV(69, STD int (*)(u32, u32, u32, u32))(g_dev, 0, 1, 3); DV(69, STD int (*)(u32, u32, u32, u32))(g_dev, 0, 2, 3);
    DV(69, STD int (*)(u32, u32, u32, u32))(g_dev, 0, 5, 2); DV(69, STD int (*)(u32, u32, u32, u32))(g_dev, 0, 6, 2); DV(69, STD int (*)(u32, u32, u32, u32))(g_dev, 0, 7, 0);
    DV(69, STD int (*)(u32, u32, u32, u32))(g_dev, 0, 11, 0);
    for (k = g_q_w3 ? 1 : 0; k < n; k++) {
        int c[4];
        if (k) {
            DV(65, STD int (*)(u32, u32, u32))(g_dev, 0, 0);
            DV(34, STD int (*)(u32, u32, const u32 *, u32, const u32 *, u32))(g_dev, g_q_rt[k - 1], 0, g_q_ts, 0, 0);
        }
        DV(65, STD int (*)(u32, u32, u32))(g_dev, 0, g_q_tex);
        q_cell(k, c);
        q_quad(c[0], c[1], c[2], c[3]);
    }
    DV(65, STD int (*)(u32, u32, u32))(g_dev, 0, 0);
    if (n == 3 && !g_q_w3) { int r[4]; r[0] = hw; r[1] = hh; r[2] = W; r[3] = H; DV(43, STD int (*)(u32, u32, const int *, u32, u32, u32, u32))(g_dev, 1, r, 1 /* TARGET */, 0xFF000000, 0x3f800000, 0); }
    if (g_q_sb) ((STD int (*)(u32))(*(u32 **)g_q_sb)[5])(g_q_sb);     /* Apply */
    if (cur) { ms_rt(cur); REL(cur); }
    if (!inscene) DV(42, STD int (*)(u32))(g_dev);
    { static int lg; if (!lg++) mslog(inscene ? "quarters composed after the HUDs" : "quarters composed at Present", n); }
}


/* Menu input filter. The game reads pads through the imported XInputGetState (IAT slot 0x67631c of XINPUT1_3.dll). While the multiscreen lobby is
 * on screen with the "choose car" button on monitor 2 (g_ms_lobby, g_ms_menu == 1), player 2's pad is reported as "nothing pressed", so only player 1
 * drives the menu of monitor 1. The pad is still reported as connected. Player 2's own polling (ms_p2_press) calls XInputGetState from its own
 * module, so it is not affected. While player 2 chooses his car (g_ms_menu == 2) his pad works normally. In a race nothing is filtered. */
extern STD int VirtualProtect(void *, u32, u32, u32 *);
/* v41 lobby input. The menus of the game react only to XInput user 0 (and the keyboard); pad 2 (user 1, our object) does not drive them.
 * In the lobby (g_lin 1) user 0 reports the merged state of users 0..3, so every pad can press its "+name"; user 1 is reported idle
 * (connected, nothing pressed) so nothing is counted twice. During the car selection of a player (g_lin 2) user 0 reports only his pad
 * (whatever its user is), user 1 is idle. In races (g_lin 0) nothing is changed. */
static int xg_real(u32 u, u8 *st) { memset(st, 0, 16); return ((STD u32 (*)(u32, u8 *))g_xgs_real)(u, st) == 0; }
static void xg_merge(u8 *d, const u8 *o) {
    int i;
    *(u16 *)(d + 4) |= *(u16 *)(o + 4);
    if (o[6] > d[6]) d[6] = o[6];
    if (o[7] > d[7]) d[7] = o[7];
    for (i = 0; i < 4; i++) { short a = *(short *)(d + 8 + 2 * i), b = *(short *)(o + 8 + 2 * i); if ((b < 0 ? -b : b) > (a < 0 ? -a : a)) *(short *)(d + 8 + 2 * i) = b; }
    *(u32 *)d += *(u32 *)o * 7 + 1;
}
static STD u32 h_XInputGetState(u32 user, u8 *st) {
    u32 r = ((STD u32 (*)(u32, u8 *))g_xgs_real)(user, st);
    if (!st || !g_lin || user > 1) return r;
    if (user == 1) { if (r == 0) memset(st + 4, 0, 12); return r; }
    if (g_lin == 1) {
        u32 u;
        for (u = 1; u < 4; u++) { u8 o[16]; if (xg_real(u, o)) { if (r != 0) { memset(st, 0, 16); r = 0; } xg_merge(st, o); } }
        return r;
    }
    {   int c = g_claim[g_lin_p & 3], ua = c >= 1 && c <= 4 ? c - 1 : -1;
        if (ua == 0) return r;
        if (ua > 0) { u8 o[16]; if (xg_real((u32)ua, o)) { int i; for (i = 0; i < 16; i++) st[i] = o[i]; return 0; } }
        if (r == 0) memset(st + 4, 0, 12);
        return r;
    }
}
static void xin_install(void) {
    u32 *slot = (u32 *)0x67631c, old; void *h; u32 real;
    if (g_xgs_real) return;
    h = LoadLibraryA("xinput1_3.dll"); if (!h) { mslog("xinput1_3.dll not found, menu pad filter off", 0); return; }
    real = (u32)GetProcAddress(h, "XInputGetState");
    if (!real || *slot != real) { mslog("XInputGetState IAT slot is not as expected, menu pad filter off", 0); return; }
    if (!VirtualProtect(slot, 4, 0x40, &old)) return;
    g_xgs_real = real; *slot = (u32)h_XInputGetState;
    VirtualProtect(slot, 4, old, &old);
    mslog("menu pad filter installed", 1);
}

static void hook_device(u32 dev) {
    u32 *vt = *(u32 **)dev; u32 *nv = VirtualAlloc(0, 0x1000, 0x3000, 4); int i;
    if (!nv || g_dev_orig) return;
    g_dev = dev;
    for (i = 0; i < 640; i++) nv[i] = vt[i];
    g_dev_orig = vt;
    nv[16] = (u32)h_Reset; nv[17] = (u32)h_Present; nv[47] = (u32)h_SetViewport; nv[37] = (u32)h_SetRenderTarget; nv[39] = (u32)h_SetDepthStencilSurface;
    nv[43] = (u32)h_Clear; nv[34] = (u32)h_StretchRect; nv[65] = (u32)h_SetTexture; nv[75] = (u32)h_SetScissorRect;
    nv[57] = (u32)h_SetRenderState; nv[92] = (u32)h_SetVertexShader; nv[107] = (u32)h_SetPixelShader;
    nv[94] = (u32)h_SetVSF; nv[109] = (u32)h_SetPSF; nv[81] = (u32)h_DP; nv[82] = (u32)h_DIP; nv[83] = (u32)h_DPUP; nv[84] = (u32)h_DIPUP;
    nv[23] = (u32)h_CreateTexture; nv[28] = (u32)h_CreateRenderTarget; nv[29] = (u32)h_CreateDepth;
    *(u32 **)dev = nv;
    puts_("device hooked"); nl(); flush();
}

static STD int h_CreateDevice(u32 d3d, u32 a, u32 t, u32 hw, u32 fl, u32 *pp, u32 *out) {
    int r; u32 hwnd = pp && pp[7] ? pp[7] : hw;
    ms_force_windowed(pp);
    r = ((STD int (*)(u32, u32, u32, u32, u32, u32 *, u32 *))g_d3d_orig_create)(d3d, a, t, hw, fl, pp, out);
    if (r >= 0 && out && *out) {
        g_bbw = pp[0]; g_bbh = pp[1]; g_bbfmt = pp[2];
        g_windowed = pp[8] ? 1 : 0; g_game_hwnd = (void *)hwnd;
        puts_("CreateDevice backbuf "); putd(pp[0]); puts_("x"); putd(pp[1]); puts_(" fmt="); putd(pp[2]); puts_(" bb="); putd(pp[3]); puts_(" ms="); putd(pp[4]); nl();
        mslog("CreateDevice windowed", g_windowed); mslog("  back buffer width", pp[0]); mslog("  height", pp[1]); mslog("  multisample", pp[4]);
        hook_device(*out);
        ms_fit_game_window();
    } else mslog("CreateDevice failed", r);
    return r;
}
static void fmod_install(void); void fmod_snapshot(void);
static void xin_install(void);
static void ms_frame_begin(void);
STD void *hook_Direct3DCreate9(u32 ver) {
#ifdef DIAG
    static int fi; if (!fi) { fi = 1; fmod_install(); }
#endif
    u32 d3d = (u32)((STD void *(*)(u32))g_real[10])(ver), *vt, *nv; int i;
    xin_install();
#ifdef DIAG
    if (!g_file) g_file = CreateFileA("splitlog.txt", 0x40000000, 1, 0, 2, 0x80, 0);
#endif
    if (!d3d) return 0;
    vt = *(u32 **)d3d; nv = VirtualAlloc(0, 0x1000, 0x3000, 4);
    if (!nv) return (void *)d3d;
    for (i = 0; i < 64; i++) nv[i] = vt[i];
    g_d3d_orig_create = vt[16]; nv[16] = (u32)h_CreateDevice;
    *(u32 **)d3d = nv;
    return (void *)d3d;
}

/* called from the scene-render stub: n = 1 start, 2 between passes, 3 after pass 2 */

#ifdef NAMEDIAG
/* namelog.txt (build with NAMEDIAG=1, off by default). Written only in split screen (mode 9): wide-string scan of the game context at
 * 4 moments of a race start, to see where the player names live and where they are overwritten. */
static void *g_nfile; static char g_nbuf[2048]; static u32 g_nlen, g_nframe;
static void nflush(void) { u32 w; if (g_nfile && g_nlen) WriteFile(g_nfile, g_nbuf, g_nlen, &w, 0); g_nlen = 0; }
static void nc(char c) { if (g_nlen >= sizeof(g_nbuf)) nflush(); g_nbuf[g_nlen++] = c; }
static void ns(const char *s) { while (*s) nc(*s++); }
static void nx(u32 v) { int i; ns("0x"); for (i = 7; i >= 0; i--) nc("0123456789abcdef"[(v >> (i * 4)) & 15]); }
static void nscan(const char *tag, u32 ctx) {
    u32 off, k, n, lines = 0;
    ns("--- "); ns(tag); ns("  ctx="); nx(ctx); ns("\n");
    /* raw dwords of the first four slots (stride 0x50 from 0xae8: 2 humans + first bots) */
    for (k = 0; k < 4; k++) {
        const u32 *p = (const u32 *)(ctx + 0xae8 + k * 0x50); u32 i;
        ns(" slot"); nc('0' + k); ns(":");
        for (i = 0; i < 20; i++) { nc(' '); nx(p[i]); }
        ns("\n");
    }
    /* every printable UTF-16 run of >= 3 chars in the first 0x2800 bytes of the context */
    for (off = 0; off + 6 <= 0x2800 && lines < 60; off += 2) {
        const u16 *w = (const u16 *)(ctx + off);
        for (n = 0; n < 40 && w[n] >= 0x20 && w[n] < 0x7f; n++) ;
        if (n >= 3 && (off == 0 || (w[-1] < 0x20 || w[-1] >= 0x7f))) {
            ns(" ctx+"); nx(off); ns(" \"");
            for (k = 0; k < n; k++) nc((char)w[k]);
            ns("\"\n"); lines++; off += n * 2;
        }
    }
    nflush();
}
static int name_mode9(u32 *ctxp) {
    u32 ctx = *(u32 *)0x9298FAC;
    if (!ctx || *(u32 *)(ctx + 0x4B0) != 9) return 0;
    *ctxp = ctx; return 1;
}
/* tag 1: before the slot table is cleared (what Lua put in PlayerInfo), 2: after the slot builder, 5: after the nickname restore */
void name_scan(int tag) {
    u32 ctx;
    if (!name_mode9(&ctx)) return;
    if (!g_nfile) g_nfile = CreateFileA("namelog.txt", 0x40000000, 1, 0, 2, 0x80, 0);
    if (!g_nfile) return;
    if (tag == 1) { g_nframe = 0; ns("\n==== new race start ====\n"); }
    nscan(tag == 1 ? "1 before slot table clear (Lua PlayerInfo)" : tag == 2 ? "2 after slot builder" : "5 after nickname restore", ctx);
}
/* once per rendered frame: look again 2 s and 20 s into the race */
static void name_tick(void) {
    u32 ctx;
    if (!g_nfile || !name_mode9(&ctx)) return;
    g_nframe++;
    if (g_nframe == 120) nscan("3 race, frame 120", ctx);
    else if (g_nframe == 1200) nscan("4 race, frame 1200", ctx);
}
#endif

void diag_mark(int n) {
    u32 *w = *(u32 **)0x84665c, *lay = *(u32 **)0x715e68; u32 i, cnt;
    if (n == 1) ms_frame_begin();
    if (n == 3 && g_pass && g_dev && g_fix) {
        /* the last viewport we set was this player's half; D3D keeps it, so restore the full one for the HUD/menus drawn afterwards */
        u32 vp[6]; vp[0] = 0; vp[1] = 0; vp[2] = g_bbw; vp[3] = g_bbh; vp[4] = 0; vp[5] = 0x3f800000;
        ((STD int (*)(u32, const u32 *))g_dev_orig[47])(g_dev, vp);
    }
    /* v63: one screen, 3-4 players, and the last frame had no player HUD (pause menu, results screen): put the pictures together right
     * after the scene, so the menu drawn afterwards lies on top of all of them (before: only over player 1's part, players 2 / 3 covered it) */
    if (n == 3 && g_q_act && !g_q_done && g_q_hudless) { g_q_early = 1; q_compose(1); }
    if (n == 3 || !lay || lay[0x3c / 4] < 2 || lay[0x3c / 4] > 4) g_pass = 0;    /* v39: 2..4 views (was: exactly 2) */
    else { const u32 *e = lay + 0x40 / 4; g_prx = e[0]; g_pry = e[1]; g_prw = e[2]; g_prh = e[3]; g_pass = n; }
    g_rt_bb = 0;
    if (n == 1) {
        g_frames++;
#ifdef NAMEDIAG
        name_tick();
#endif
    }
    if (!ON) return;
    draws_flush();
    puts_("=== MARK "); putd(n); puts_(" fix="); putd(g_fix); nl();
    if (w) { puts_("  renderer w="); putd(w[2]); puts_(" h="); putd(w[3]); nl(); }
    if (lay) {
        cnt = lay[0x3c / 4]; puts_("  layout count="); putd(cnt); nl();
        for (i = 0; i < cnt && i < 4; i++) { const u32 *e = lay + (0x40 + i * 0x18) / 4; puts_("   e"); putd(i); puts_(": x="); putd(e[0]); puts_(" y="); putd(e[1]); puts_(" w="); putd(e[2]); puts_(" h="); putd(e[3]); puts_(" player="); putx(e[4]); puts_(" idx="); putd(e[5]); nl(); }
    }
}

/* ---- split-screen audio: one FMOD listener per player -----------------------------------------------------------
   0x4807E0 (audio camera update, called from 0x48ACFA) sets the single FMOD listener only when 1 camera is passed.
   In split screen we make the game use 2 listeners and feed listener 1 with player 2's camera. */
extern STD int VirtualProtect(void *, u32, u32, u32 *);
typedef STD int (*fn_numl)(u32 sys, int n);
typedef STD int (*fn_setl)(u32 sys, int idx, const float *pos, const float *vel, const float *fwd, const float *up);
static void set_numl_imm(u8 v) {
    u8 *m = (u8 *)0x4212D4; u32 o, t;
    if (*m == v || m[-1] != 0x6A) return;
    if (!VirtualProtect(m, 1, 0x40, &o)) return;
    *m = v; VirtualProtect(m, 1, o, &t);
}
static int cam_ok(u32 p) { return p > 0x10000 && p < 0x7FFF0000; }
/* ---- v53: automatic sound report in multiscreen.log (SoundLog=1, default on). In every race with 2+ views, 8, 25 and 50 seconds
 * after the start: what the game passes (views, count after the cap, [0x84648C]), the FMOD listeners, every car (human flag, sound flag
 * +0xA354, position, distance to the nearest view camera) and every playing FMOD channel (sound name, virtual or real, audibility,
 * volume, priority, 3D, position, nearest camera). Nothing is changed, only read. ---- */
typedef STD int (*f_s_pi)(u32, int *);
typedef STD int (*f_s_getch)(u32, int, u32 *);
typedef STD int (*f_s_getl)(u32, int, float *, float *, float *, float *);
typedef STD int (*f_c_pb)(u32, u8 *);
typedef STD int (*f_c_pf)(u32, float *);
typedef STD int (*f_c_pi)(u32, int *);
typedef STD int (*f_c_pu)(u32, u32 *);
typedef STD int (*f_c_3d)(u32, float *, float *);
typedef STD int (*f_snd_name)(u32, char *, int);
typedef STD int (*f_g_pf)(u32, float *); typedef STD int (*f_g_pb)(u32, u8 *); typedef STD int (*f_g_pi)(u32, int *); typedef STD int (*f_c_pg)(u32, u32 *);
static struct { f_g_pf gvol; f_g_pb gpause, gmute, dact, dbyp; f_g_pi gnch; f_c_pg cgrp; } G;
static struct { f_s_pi playing, numl, swch; f_s_getch getch; f_s_getl getl; f_c_pb isplay, isvirt, paused; f_c_pf aud, vol, freq; f_c_pi pri; f_c_pu mode, cursnd; f_c_3d pos3d; f_snd_name name; int ok; } F;
static char g_sl[512]; static int g_sln;
static void sl_s(const char *t) { while (*t && g_sln < 500) g_sl[g_sln++] = *t++; }
static void sl_d(int v) { char d[12]; int k = 0; u32 u = (u32)v; if (v < 0) { sl_s("-"); u = (u32)-v; } if (!u) d[k++] = '0'; while (u) { d[k++] = '0' + u % 10; u /= 10; } while (k && g_sln < 500) g_sl[g_sln++] = d[--k]; }
static void sl_f(float f) { int i; if (!(f == f)) { sl_s("nan"); return; } if (f > 1e8f || f < -1e8f) { sl_s(f > 0 ? "big" : "-big"); return; } if (f < 0) { sl_s("-"); f = -f; } i = (int)f; sl_d(i); sl_s("."); i = (int)((f - (float)i) * 100.0f); if (i < 10) sl_s("0"); sl_d(i); }
static void sl_end(void) { u32 w; if (!g_ms_log) ms_log("log", 0); if (g_ms_log && g_ms_log != (void *)-1) { g_sl[g_sln++] = '\r'; g_sl[g_sln++] = '\n'; WriteFile(g_ms_log, g_sl, g_sln, &w, 0); } g_sln = 0; }
static int fm_load(void) {
    void *h;
    if (F.ok) return F.ok > 0;
    F.ok = -1; h = LoadLibraryA("fmodex.dll"); if (!h) { mslog("sound report: fmodex.dll not found", 0); return 0; }
#define GP(v, t, n) F.v = (t)GetProcAddress(h, n); if (!F.v) mslog("sound report: missing " #v, 0);
    GP(playing, f_s_pi, "?getChannelsPlaying@System@FMOD@@QAG?AW4FMOD_RESULT@@PAH@Z")
    GP(numl, f_s_pi, "?get3DNumListeners@System@FMOD@@QAG?AW4FMOD_RESULT@@PAH@Z")
    GP(swch, f_s_pi, "?getSoftwareChannels@System@FMOD@@QAG?AW4FMOD_RESULT@@PAH@Z")
    GP(getch, f_s_getch, "?getChannel@System@FMOD@@QAG?AW4FMOD_RESULT@@HPAPAVChannel@2@@Z")
    GP(getl, f_s_getl, "?get3DListenerAttributes@System@FMOD@@QAG?AW4FMOD_RESULT@@HPAUFMOD_VECTOR@@000@Z")
    GP(isplay, f_c_pb, "?isPlaying@Channel@FMOD@@QAG?AW4FMOD_RESULT@@PA_N@Z")
    GP(isvirt, f_c_pb, "?isVirtual@Channel@FMOD@@QAG?AW4FMOD_RESULT@@PA_N@Z")
    GP(paused, f_c_pb, "?getPaused@Channel@FMOD@@QAG?AW4FMOD_RESULT@@PA_N@Z")
    GP(aud, f_c_pf, "?getAudibility@Channel@FMOD@@QAG?AW4FMOD_RESULT@@PAM@Z")
    GP(vol, f_c_pf, "?getVolume@Channel@FMOD@@QAG?AW4FMOD_RESULT@@PAM@Z")
    GP(freq, f_c_pf, "?getFrequency@Channel@FMOD@@QAG?AW4FMOD_RESULT@@PAM@Z")
    GP(pri, f_c_pi, "?getPriority@Channel@FMOD@@QAG?AW4FMOD_RESULT@@PAH@Z")
    GP(mode, f_c_pu, "?getMode@Channel@FMOD@@QAG?AW4FMOD_RESULT@@PAI@Z")
    GP(cursnd, f_c_pu, "?getCurrentSound@Channel@FMOD@@QAG?AW4FMOD_RESULT@@PAPAVSound@2@@Z")
    GP(pos3d, f_c_3d, "?get3DAttributes@Channel@FMOD@@QAG?AW4FMOD_RESULT@@PAUFMOD_VECTOR@@0@Z")
    GP(name, f_snd_name, "?getName@Sound@FMOD@@QAG?AW4FMOD_RESULT@@PADH@Z")
#undef GP
#define GQ(v, t, n) G.v = (t)GetProcAddress(h, n); if (!G.v) mslog("sound report: missing " #v, 0);
    GQ(gvol, f_g_pf, "?getVolume@ChannelGroup@FMOD@@QAG?AW4FMOD_RESULT@@PAM@Z")
    GQ(gpause, f_g_pb, "?getPaused@ChannelGroup@FMOD@@QAG?AW4FMOD_RESULT@@PA_N@Z")
    GQ(gmute, f_g_pb, "?getMute@ChannelGroup@FMOD@@QAG?AW4FMOD_RESULT@@PA_N@Z")
    GQ(gnch, f_g_pi, "?getNumChannels@ChannelGroup@FMOD@@QAG?AW4FMOD_RESULT@@PAH@Z")
    GQ(dact, f_g_pb, "?getActive@DSP@FMOD@@QAG?AW4FMOD_RESULT@@PA_N@Z")
    GQ(dbyp, f_g_pb, "?getBypass@DSP@FMOD@@QAG?AW4FMOD_RESULT@@PA_N@Z")
    GQ(cgrp, f_c_pg, "?getChannelGroup@Channel@FMOD@@QAG?AW4FMOD_RESULT@@PAPAVChannelGroup@2@@Z")
#undef GQ
    if (!F.getch || !F.isplay) return 0;
    F.ok = 1; return 1;
}
static float d2(const float *a, const float *b) { float x = a[0] - b[0], y = a[1] - b[1], z = a[2] - b[2]; return x * x + y * y + z * z; }
static float fsq(float v) { float r = v > 1.0f ? v / 2.0f : 1.0f; int i; if (!(v > 0.0f)) return 0.0f; for (i = 0; i < 30; i++) r = 0.5f * (r + v / r); return r; }
static void near_cam(const float *p, u32 *cams, int n) {
    int i, bi = -1; float bd = 0;
    for (i = 0; i < n; i++) { float d; if (!cams || !cam_ok(cams[i])) continue; d = d2(p, (const float *)(cams[i] + 0x70)); if (bi < 0 || d < bd) { bi = i; bd = d; } }
    sl_s(" nearcam "); sl_d(bi + 1); sl_s(" dist "); sl_f(fsq(bd));
}
/* v57: name of an FMOD channel group from the game's group list (0x737698 groups, 0x737718 names of 9 bytes, count 0x846494) */
static void sl_grp(u32 g) {
    int i, n = *(int *)0x846494;
    if (!g) { sl_s("none"); return; }
    for (i = 0; i < n && i < 32; i++) if (((u32 *)0x737698)[i] == g) { char nm[10]; int j; for (j = 0; j < 9; j++) nm[j] = ((char *)0x737718)[i * 9 + j]; nm[9] = 0; sl_s(nm); return; }
    sl_s("other");
}
/* v57: groups, engine DSP slots (pool [0x9298FB0]) and the engine sound object of every human car (car+0x8624) */
static void snd_struct(u32 lay) {
    int i, n = *(int *)0x846494; u32 pool = *(u32 *)0x9298FB0;
    sl_s("--- channel groups "); sl_d(n); sl_end();
    for (i = 0; i < n && i < 32; i++) {
        u32 g = ((u32 *)0x737698)[i]; float v = -1; u8 pa = 0, mu = 0; int nc = -1;
        if (G.gvol) G.gvol(g, &v); if (G.gpause) G.gpause(g, &pa); if (G.gmute) G.gmute(g, &mu); if (G.gnch) G.gnch(g, &nc);
        sl_s(" group "); sl_d(i); sl_s(" "); sl_grp(g); sl_s(" vol "); sl_f(v); sl_s(pa ? " PAUSED" : ""); sl_s(mu ? " MUTED" : ""); sl_s(" channels "); sl_d(nc); sl_end();
    }
    if (pool) {
        int c = *(int *)pool;
        sl_s("--- engine DSP slots "); sl_d(c); sl_s(" voices "); sl_d(*(int *)(pool + 8)); sl_end();
        for (i = 0; i < c && i < 37; i++) {
            u32 sl = pool + 0x10 + 0x130 * i, d = *(u32 *)sl; u8 ac = 0, by = 0; char nm[33]; int j;
            for (j = 0; j < 32; j++) nm[j] = *(char *)(sl + 0xC + j); nm[32] = 0;
            if (d && G.dact) G.dact(d, &ac); if (d && G.dbyp) G.dbyp(d, &by);
            sl_s(" slot "); sl_d(i); sl_s(" "); sl_s(nm); sl_s(" type "); sl_d(*(int *)(sl + 8)); sl_s(" group "); sl_grp(*(u32 *)(sl + 4));
            sl_s(" attached "); sl_d(*(u8 *)(sl + 0x10C)); sl_s(" active "); sl_d(ac); sl_s(" bypass "); sl_d(by); sl_end();
        }
    }
    { u32 b = *(u32 *)(lay + 0x14), e = *(u32 *)(lay + 0x18), k;
      if (b && e > b && e - b <= 4 * 16) for (k = 0; k < (e - b) / 4; k++) {
          u32 pl = ((u32 *)b)[k], car = pl ? *(u32 *)(pl + 0x294) : 0, es;
          if (!car || *(u8 *)(car + 0xA354)) continue;
          es = car + 0x8624;
          sl_s(" human car "); sl_d((int)k); sl_s(" engine group "); sl_grp(*(u32 *)(es + 0x194)); sl_s(" bay slot "); sl_d(*(int *)(es + 0xB08));
          sl_s(" highpass slot "); sl_d(*(int *)(es + 0xB0C)); sl_s(" lod "); sl_d(*(u8 *)(es + 0xC6)); sl_s(" bay flag "); sl_d(*(u8 *)(es + 0x191)); sl_end();
      } }
}
static int g_sr_on = -1; static u32 g_sr_t0, g_sr_last; static int g_sr_step;
/* v54: engine trace, every 2 s from 6 s to 60 s of a race: per human car its speed (distance moved) and the channels within 12 m of it
 * (volume, frequency, audibility, paused / virtual) */
static float g_et_pos[4][3]; static int g_et_have;
static void eng_trace(u32 lay, u32 *cams, int nv, int sec) {
    u32 sys = *(u32 *)0x7640FC, b = *(u32 *)(lay + 0x14), e = *(u32 *)(lay + 0x18), k; int h = 0, ch;
    float cp[4][3]; int nc = 0;
    if (!b || e <= b || e - b > 4 * 16) return;
    for (k = 0; k < (e - b) / 4 && nc < 4; k++) {
        u32 pl = ((u32 *)b)[k], car = pl ? *(u32 *)(pl + 0x294) : 0;
        if (!car || *(u8 *)(car + 0xA354)) continue;      /* human cars: full sound set */
        cp[nc][0] = *(float *)(car + 0x1F0); cp[nc][1] = *(float *)(car + 0x1F4); cp[nc][2] = *(float *)(car + 0x1F8);
        sl_s("ENG t "); sl_d(sec); sl_s(" human car "); sl_d(nc + 1); sl_s(" (car "); sl_d((int)k); sl_s(")");
        if (g_et_have & (1 << nc)) { sl_s(" moved "); sl_f(fsq(d2(cp[nc], g_et_pos[nc]))); }
        g_et_pos[nc][0] = cp[nc][0]; g_et_pos[nc][1] = cp[nc][1]; g_et_pos[nc][2] = cp[nc][2]; g_et_have |= 1 << nc;
        near_cam(cp[nc], cams, nv); sl_end(); nc++;
    }
    for (ch = 0; ch < 1024; ch++) {
        u32 c = 0, md = 0; u8 pl = 0, vi = 0, pa = 0; float au = -1, vo = -1, fq = -1, p[3], v[3]; int j, bj = -1; float bd = 0;
        if (F.getch(sys, ch, &c) != 0 || !c) continue;
        if (F.isplay(c, &pl) != 0 || !pl) continue;
        if (!F.mode || F.mode(c, &md) != 0 || !(md & 0x10) || !F.pos3d || F.pos3d(c, p, v) != 0) continue;
        for (j = 0; j < nc; j++) { float d = d2(p, cp[j]); if (bj < 0 || d < bd) { bj = j; bd = d; } }
        if (bj < 0 || bd > 144.0f) continue;
        if (F.isvirt) F.isvirt(c, &vi); if (F.paused) F.paused(c, &pa); if (F.aud) F.aud(c, &au); if (F.vol) F.vol(c, &vo); if (F.freq) F.freq(c, &fq);
        if (pa && !(vo > 0.0f)) continue;
        sl_s("  car "); sl_d(bj + 1); sl_s(" ch "); sl_d(ch); sl_s(" at "); sl_f(fsq(bd)); sl_s(" m vol "); sl_f(vo); sl_s(" freq "); sl_d((int)fq); sl_s(" aud "); sl_f(au);
        { u32 g = 0; if (G.cgrp && G.cgrp(c, &g) == 0) { sl_s(" grp "); sl_grp(g); } }
        if (pa) sl_s(" paused"); if (vi) sl_s(" VIRTUAL"); sl_end();
    }
}
static void snd_report(u32 count, u32 *cams) {
    typedef STD u32 (*fn_tc)(void); static fn_tc tc;
    u32 lay = *(u32 *)0x715E68, sys = *(u32 *)0x7640FC, now; int nv = lay ? *(int *)(lay + 0x3C) : 0, i;
    static const u32 at[3] = {8000, 25000, 50000};
    if (g_sr_on < 0) { g_sr_on = GetPrivateProfileIntA("multiscreen", "SoundLog", 0, ".\\multiscreen.ini"); mslog("SoundLog", g_sr_on); }
    if (!g_sr_on || nv < 2 || nv > 4 || !sys) return;
    if (!tc) { tc = (fn_tc)GetProcAddress(LoadLibraryA("kernel32.dll"), "GetTickCount"); if (!tc) return; }
    now = tc();
    if (!g_sr_t0 || now - g_sr_last > 3000) { g_sr_t0 = now; g_sr_step = 0; g_et_have = 0; }
    g_sr_last = now;
    { static u32 lastsec = 0xFFFFFFFF; u32 sec = (now - g_sr_t0) / 1000;
      if (sec >= 6 && sec <= 60 && !(sec & 1) && sec != lastsec && fm_load()) { lastsec = sec; eng_trace(lay, cams, nv, (int)sec); }
      if (sec < 6) lastsec = 0xFFFFFFFF; }
    if (g_sr_step >= 3 || now - g_sr_t0 < at[g_sr_step]) return;
    g_sr_step++;
    if (!fm_load()) return;
    sl_s("=== SOUND REPORT "); sl_d(g_sr_step); sl_s(" at "); sl_d((int)((now - g_sr_t0) / 1000)); sl_s(" s: views "); sl_d(nv); sl_s(" count from game "); sl_d((int)count);
    sl_s(" [0x84648C] "); sl_d(*(int *)0x84648C); sl_end();
    snd_struct(lay);
    { int a = -1, b = -1, c = -1; if (F.playing) F.playing(sys, &a); if (F.swch) F.swch(sys, &b); if (F.numl) F.numl(sys, &c);
      sl_s("FMOD channels playing "); sl_d(a); sl_s(" software channels "); sl_d(b); sl_s(" listeners "); sl_d(c); sl_end();
      for (i = 0; i < c && i < 4 && F.getl; i++) { float p[3], v[3], f[3], u[3]; if (F.getl(sys, i, p, v, f, u) != 0) continue; sl_s(" listener "); sl_d(i + 1); sl_s(" pos "); sl_f(p[0]); sl_s(","); sl_f(p[1]); sl_s(","); sl_f(p[2]); sl_end(); } }
    for (i = 0; i < nv && cams; i++) if (cam_ok(cams[i])) { const float *c = (const float *)(cams[i] + 0x70); sl_s(" camera "); sl_d(i + 1); sl_s(" pos "); sl_f(c[0]); sl_s(","); sl_f(c[1]); sl_s(","); sl_f(c[2]); sl_end(); }
    { u32 b = *(u32 *)(lay + 0x14), e = *(u32 *)(lay + 0x18), k;
      if (b && e > b && e - b <= 4 * 16) for (k = 0; k < (e - b) / 4; k++) {
          u32 pl = ((u32 *)b)[k], car = pl ? *(u32 *)(pl + 0x294) : 0;
          sl_s(" car "); sl_d((int)k); sl_s(" player "); sl_d(pl ? (int)*(u32 *)(pl + 0x2bc) : -1);
          if (car) { const float *p = (const float *)(car + 0x1F0); sl_s(" soundflag "); sl_d(*(u8 *)(car + 0xA354)); sl_s(" pos "); sl_f(p[0]); sl_s(","); sl_f(p[1]); sl_s(","); sl_f(p[2]); near_cam(p, cams, nv); }
          sl_end();
      } }
    { int n = 0, nvirt = 0, npause = 0, ch;
      for (ch = 0; ch < 1024; ch++) {
          u32 c = 0, snd = 0, md = 0; u8 pl = 0, vi = 0, pa = 0; float au = -1, vo = -1, p[3] = {0, 0, 0}, v[3]; int pr = -1; char nm[40];
          if (F.getch(sys, ch, &c) != 0 || !c) continue;
          if (F.isplay(c, &pl) != 0 || !pl) continue;
          n++;
          if (F.isvirt) F.isvirt(c, &vi); if (F.paused) F.paused(c, &pa); if (F.aud) F.aud(c, &au); if (F.vol) F.vol(c, &vo); if (F.pri) F.pri(c, &pr); if (F.mode) F.mode(c, &md);
          if (vi) nvirt++; if (pa) npause++;
          nm[0] = 0; if (F.cursnd && F.cursnd(c, &snd) == 0 && snd && F.name) { F.name(snd, nm, 39); nm[39] = 0; }
          sl_s("  ch "); sl_d(ch); sl_s(" "); sl_s(nm[0] ? nm : "?"); sl_s(vi ? " VIRTUAL" : " real"); if (pa) sl_s(" paused");
          sl_s(" aud "); sl_f(au); sl_s(" vol "); sl_f(vo); sl_s(" pri "); sl_d(pr);
          { float fq = -1; if (F.freq) F.freq(c, &fq); sl_s(" freq "); sl_d((int)fq); }
          if (md & 0x10) { if (F.pos3d) F.pos3d(c, p, v); sl_s(md & 0x40000 ? " 3D headrel" : " 3D"); sl_s(" pos "); sl_f(p[0]); sl_s(","); sl_f(p[1]); sl_s(","); sl_f(p[2]); if (!(md & 0x40000)) near_cam(p, cams, nv); }
          else sl_s(" 2D");
          sl_end();
      }
      sl_s("=== channels playing "); sl_d(n); sl_s(" virtual "); sl_d(nvirt); sl_s(" paused "); sl_d(npause); sl_end(); }
}

void audio_fix(u32 count, u32 *cams) {
    snd_report(count, cams);
    g_lc = count; if (cams) { g_lcams[0] = cams[0]; g_lcams[1] = cams[1]; }
    u32 st = *(u32 *)0x9298FAC, lay = *(u32 *)0x715E68;
    /* v39: one listener per view, 2..4 views (FMOD Ex allows up to 4 listeners) */
    int nv = lay ? *(int *)(lay + 0x3C) : 0, i;
    int split = st && *(u32 *)(st + 0x4B0) == 9 && nv >= 2 && nv <= 4 && cams;
    u32 sys = *(u32 *)0x7640FC;
    static const float zero[3] = {0, 0, 0};
    if (split) for (i = 0; i < nv; i++) if (!cam_ok(cams[i])) split = 0;
    {   /* v43: AudioListeners in multiscreen.ini (default 2): at most this many FMOD listeners (the cameras of players 1..n) */
        static int cap = -1;
        if (cap < 0) { cap = GetPrivateProfileIntA("multiscreen", "AudioListeners", 4, ".\\multiscreen.ini"); if (cap < 1) cap = 1; if (cap > 4) cap = 4; mslog("AudioListeners", cap); }
        if (nv > cap) nv = cap;
        if (nv < 2) split = 0;
    }
    if (!g_afix) split = 0;
    {   /* v55: F9 test of the FMOD listener count during a race: 0 as configured, 1 one listener (camera 1), 2 two (cameras 1, 2),
         * 3 four (the last camera repeated). Every press is logged. */
        int L = nv, j;
        if (split && g_lmode == 1) L = 1; else if (split && g_lmode == 2) L = nv < 2 ? nv : 2; else if (split && g_lmode == 3) L = 4;
        { static int lm = -1, ll = -1; if (split && (lm != g_lmode || ll != L)) { lm = g_lmode; ll = L; mslog("F9 listener test: mode", g_lmode); mslog("  FMOD listeners", L); mslog("  views", nv); } }
        set_numl_imm(split ? (u8)L : 1);
        if (!split || !sys) { g_numl_state = 1; return; }
        ((fn_numl)0x6084EA)(sys, L);
        for (i = 0; i < L; i++) {
            const float *c;
            j = i < nv ? i : nv - 1;
            if (count == 1 && i == 0 && L == nv) continue;
            c = (const float *)cams[j];
            ((fn_setl)0x6084F0)(sys, i, c + 0x70 / 4, zero, c + 0x60 / 4, c + 0x50 / 4);
        }
    }
    g_numl_state = 2;
}

/* F10 snapshot: raw state of the car sound objects passed to 0x41AE60 */
void snd_log(u32 car) {
    u32 i;
    if (g_snd <= 0 || !g_file) return;
    g_snd--;
    puts_("CAR "); putx(car); nl();
    for (i = 0; i < 0xB40; i += 4) {
        u32 v = *(u32 *)(car + i);
        if (v) { puts_(" +"); putx(i); puts_("="); putx(v); puts_(" "); putf(v); nl(); }
    }
    flush();
}

/* ---- FMOD call logging: IAT slots of the exe are redirected to logging thunks (payload.s: s_fm0..) ---- */
#define NFM 12
static const u32 fm_slot[NFM] = {0x676418,0x676434,0x676470,0x676410,0x6763d4,0x6763f4,0x67640c,0x676400,0x6763c0,0x6763dc,0x676444,0x676440};
static const char *const fm_name[NFM] = {"Ch.setVolume","Ch.set3DAttributes","Ch.set3DMinMax","Ch.setFrequency","Ch.setPaused","Sys.playSound","Ch.stop","Ch.setPriority","Ch.set3DSpread","Grp.setVolume","Ch.getAudibility","Sys.update"};
u32 g_fm_orig[NFM];
static u32 g_fm_cnt[NFM]; static int g_fm_cap;
extern char s_fm_tab[];   /* NFM thunks, FM_STRIDE bytes apart */
#define FM_STRIDE 32
void fmod_log(u32 id, u32 *a) {
    g_fm_cnt[id]++;
    if (g_fm_cap > 0 && g_file && id != 11) {
        g_fm_cap--;
        puts_("FM "); puts_(fm_name[id]); puts_(" this="); putx(a[0]);
        if (id == 1) { int j; puts_(" pos="); for (j = 0; j < 3; j++) { putf(*(u32 *)(a[1] + j * 4)); puts_(","); } }
        else { puts_(" "); putf(a[1]); puts_(" "); putf(a[2]); puts_(" "); putx(a[3]); }
        nl();
    }
}
void fmod_snapshot(void) {
    int i;
    puts_("FMOD call counters since last snapshot"); nl();
    for (i = 0; i < NFM; i++) { puts_(" "); puts_(fm_name[i]); puts_(" "); putd(g_fm_cnt[i]); g_fm_cnt[i] = 0; nl(); }
    g_fm_cap = 700;
}
static void fmod_install(void) {
    int i; u32 o, t;
    for (i = 0; i < NFM; i++) {
        u32 *slot = (u32 *)fm_slot[i];
        g_fm_orig[i] = *slot;
        if (VirtualProtect(slot, 4, 0x40, &o)) { *slot = (u32)(s_fm_tab + i * FM_STRIDE); VirtualProtect(slot, 4, o, &t); }
    }
}

/* ======== v30: HUD in split screen / multiscreen ======== */
/* screen point (virtual HUD units of the whole screen) of a damage indicator -> the same point inside the rectangle of this player */
static void dilog(int k, u32 player, u32 cam, const int *r, float x0, float y0, float x1, float y1, float vw, float vh) {
#ifdef DIAG
    static int c; u32 lay = *(u32 *)0x715E68;
    if (!g_file || (c++ % 10)) return;
    puts_("DI k="); putd(k); puts_(" pl="); putx(player); puts_(" cam="); putx(cam);
    if (lay) { puts_(" e0pl="); putx(*(u32 *)(lay + 0x50)); puts_(" e1pl="); putx(*(u32 *)(lay + 0x68)); }
    if (r) { puts_(" rect="); putd(r[0]); puts_(","); putd(r[1]); puts_(","); putd(r[2]); puts_(","); putd(r[3]); }
    puts_(" in="); putf(*(u32 *)&x0); puts_(","); putf(*(u32 *)&y0); puts_(" out="); putf(*(u32 *)&x1); puts_(","); putf(*(u32 *)&y1);
    puts_(" V="); putf(*(u32 *)&vw); puts_(","); putf(*(u32 *)&vh);
    { u32 v = *(u32 *)0x9298FC0; if (v) { u32 b = *(u32 *)(v + 4); if (b) { puts_(" view0="); putx(*(u32 *)(*(u32 *)b + 4) + 0x20); puts_(" view1="); if (*(u32 *)(b + 4) > 0x10000) putx(*(u32 *)(*(u32 *)(b + 4) + 4) + 0x20); } } }
    nl(); flush();
#else
    (void)k; (void)player; (void)cam; (void)r; (void)x0; (void)y0; (void)x1; (void)y1; (void)vw; (void)vh;
#endif
}
void map_log(float *pos, u32 player) {
#ifdef DIAG
    static int c;
    if (!g_file || !pos || (c++ % 30)) return;
    puts_("MAP pl="); putx(player); puts_(" pos="); putf(*(u32 *)&pos[0]); puts_(","); putf(*(u32 *)&pos[1]); puts_(" p2="); putf(*(u32 *)&pos[2]); puts_(","); putf(*(u32 *)&pos[3]);
    puts_(" off="); putf(*(u32 *)0x84AD74); puts_(","); putf(*(u32 *)0x84AD78); puts_(" size="); putf(*(u32 *)0x84AD7C); puts_(","); putf(*(u32 *)0x84AD80);
    nl(); flush();
#else
    (void)pos; (void)player;
#endif
}
/* damage indicators in split screen: size/offset scaled to the player's half, sprites outside the half skipped */
static float g_di_scale, g_di_top, g_di_bot; static int g_di_saved, g_di_clip;
void di_begin(u32 player) {
    u32 lay = *(u32 *)0x715E68, dev = *(u32 *)0x84665C; int k, n, sh; int *r;
    g_di_clip = 0;
    if (!lay || !dev) return;
    n = *(int *)(lay + 0x3C);
    if (n < 2 || n > 4) return;
    for (k = 0; k < n; k++) if (*(u32 *)(lay + 0x50 + 0x18 * k) == player) break;
    if (k == n) return;
    r = (int *)(lay + 0x40 + 0x18 * k); sh = *(int *)(dev + 0xC);
    if (sh <= 0 || r[3] <= 0 || r[3] >= sh) return;          /* whole screen (multiscreen): nothing to change */
    g_di_scale = *(float *)0x84ADC0; g_di_saved = 1;
    *(float *)0x84ADC0 = g_di_scale * (float)r[3] / (float)sh;
    { float vh = *(float *)0x716034; g_di_top = vh * (float)r[1] / (float)sh; g_di_bot = vh * (float)(r[1] + r[3]) / (float)sh; g_di_clip = vh > 0.0f; }
}
void di_end(void) { if (g_di_saved) { *(float *)0x84ADC0 = g_di_scale; g_di_saved = 0; } g_di_clip = 0; }
int di_visible(float y) {
    int v = !g_di_clip || (y >= g_di_top && y <= g_di_bot);
#ifdef DIAG
    { static int c; if (g_file && !(c++ % 20)) { puts_("DV y="); putf(*(u32 *)&y); puts_(" top="); putf(*(u32 *)&g_di_top); puts_(" bot="); putf(*(u32 *)&g_di_bot);
      puts_(" clip="); putd(g_di_clip); puts_(" vis="); putd(v); puts_(" scale="); putf(*(u32 *)0x84ADC0); puts_(" VH="); putf(*(u32 *)0x716034); nl(); flush(); } }
#endif
    return v;
}
void dimap(float *x, float *y, u32 player, u32 hud, u32 cam) {
    u32 lay = *(u32 *)0x715E68; int k, n; int *r; float sx, sy, vw, vh, x0 = x ? *x : 0, y0 = y ? *y : 0;
    if (!lay || !hud || !x || !y) return;
    n = *(int *)(lay + 0x3C);
    if (n < 2 || n > 4) return;
    for (k = 0; k < n; k++) if (*(u32 *)(lay + 0x50 + 0x18 * k) == player) break;
    if (k == n) return;
    r = (int *)(lay + 0x40 + 0x18 * k);
    sx = *(float *)(hud + 0x19A0); sy = *(float *)(hud + 0x19A4); vw = *(float *)0x716030; vh = *(float *)0x716034;
    if (!(sx > 0.0f) || !(sy > 0.0f) || !(vw > 0.0f) || !(vh > 0.0f) || r[2] <= 0 || r[3] <= 0) return;
    if (x0 < -0.05f * vw || x0 > 1.05f * vw || y0 < -0.05f * vh || y0 > 1.05f * vh) { *x = -100000.0f; *y = -100000.0f; }   /* outside this player's view: do not let it land in the other half */
    else {
        *x = (float)r[0] / sx + *x * ((float)r[2] / sx) / vw;
        *y = (float)r[1] / sy + *y * ((float)r[3] / sy) / vh;
    }
    dilog(k, player, cam, r, x0, y0, *x, *y, vw, vh);
}

/* minimap in split screen (derby): SplitMap in multiscreen.ini = 0 none, 1 player 1, 2 player 2 (default), 3 both.
 * The map offset (DerbyMapOffset y, 0x84AD78) is scaled to the player's half, the size (DerbyMapSize, 0x84AD7C) by (1 + k) / 2. */
static int g_split_map = -1, g_mo_saved; static float g_mo[3];
int split_map_ok(u32 player, int gtype) {
    u32 lay = *(u32 *)0x715E68, dev = *(u32 *)0x84665C; int who, sh; int *r; float k, s;
    float *off = (float *)0x84AD74, *size = (float *)0x84AD7C;
    if (g_split_map < 0) { g_split_map = GetPrivateProfileIntA("multiscreen", "SplitMap", 15, ".\\multiscreen.ini"); mslog("SplitMap", g_split_map); }
    /* v39: 2 or 3 views; SplitMap bits: 1 player 1, 2 player 2, 4 player 3 */
    { int n = lay ? *(int *)(lay + 0x3C) : 0, k;
      if (gtype != 3 || n < 2 || n > 4) return 0;
      for (k = 0; k < n; k++) if (*(u32 *)(lay + 0x50 + 0x18 * k) == player) break;
      if (k == n) return 0;
      who = 1 << k;
      if (!(g_split_map & who)) return 0;
      r = (int *)(lay + 0x40 + 0x18 * k); }
    sh = dev ? *(int *)(dev + 0xC) : 0;
    if (sh > 0 && r[3] > 0 && !g_mo_saved) {
        k = (float)r[3] / (float)sh; s = (1.0f + k) * 0.5f;
        g_mo[0] = off[1]; g_mo[1] = size[0]; g_mo[2] = size[1]; g_mo_saved = 1;
        off[1] *= k; size[0] *= s; size[1] *= s;
    }
    { static int lg; if (!lg++) mslog("split screen minimap for player", who); }
    return 1;
}
void split_map_end(void) {
    float *off = (float *)0x84AD74, *size = (float *)0x84AD7C;
    if (g_mo_saved) { off[1] = g_mo[0]; size[0] = g_mo[1]; size[1] = g_mo[2]; g_mo_saved = 0; }
}

/* DIAG: damage bar of each HUD (derby meter, 0x4E6EA0), every 60th call per HUD */
void dbar_log(float *xy, u32 state, u32 hud) {
#ifdef DIAG
    static u32 hh[2]; static int cnt[2]; int k, i; u32 pl;
    if (!g_file || !state || !hud) return;
    for (k = 0; k < 2; k++) if (hh[k] == hud) break;
    if (k == 2) { for (k = 0; k < 2; k++) if (!hh[k]) { hh[k] = hud; break; } }
    if (k == 2) { hh[0] = hh[1] = 0; return; }
    if (cnt[k]++ % 60) return;
    pl = *(u32 *)state;
    puts_("DBAR"); putd(k); puts_(" hud="); putx(hud); puts_(" player="); putx(pl); puts_(" car="); putd(pl ? *(int *)(pl + 0x2C4) : -1);
    puts_(" spr228="); putx(*(u32 *)(hud + 0x228)); puts_(" spr230="); putx(*(u32 *)(hud + 0x230)); puts_(" spr238="); putx(*(u32 *)(hud + 0x238));
    puts_(" x="); putf(*(u32 *)&xy[0]); puts_(" y="); putf(*(u32 *)&xy[1]); puts_(" a3="); putx(*(u32 *)&xy[2]); puts_(" a4="); putf(*(u32 *)&xy[3]);
    puts_(" st:"); for (i = 1; i < 8; i++) { puts_(" "); putf(*(u32 *)(state + 4 * i)); }
    puts_(" t6a4="); putd(*(int *)(hud + 0x6A4)); puts_(" ptime="); putd(pl ? *(int *)(pl + 0x30C) : -1);
    nl(); flush();
#else
    (void)xy; (void)state; (void)hud;
#endif
}
