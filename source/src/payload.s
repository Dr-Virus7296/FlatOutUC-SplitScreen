# FlatOut: Ultimate Carnage - splitscreen patch payload (assembly part of the DLL; hook bodies called from patched call sites in the game).
# All calls/jumps into the game go through absolute pointer slots, so the code does not depend on where the DLL is loaded.
.intel_syntax noprefix
.text

# NAMELOG n: calls name_scan(n) (diag.c) only in the NAMEDIAG=1 build; nothing is assembled otherwise
.macro NAMELOG n
.ifdef NAMEDIAG
    pushad
    push \n
    call name_scan
    add  esp,4
    popad
.endif
.endm

.globl g_kb2, w_getls, w_setdl, s_drv, s_hud, w_getcf, w_getdk, w_setpl, w_setcl, w_setli, s_loadfile, s_fincall, s_dicall, s_didraw, s_dicam, s_dimap, s_ssf1, s_ssf2, s_map, s_mapcall, s_dbar, xidx, s_aspect, w_getmon, w_setms, w_getmst, w_setmir, w_getp2, w_getms, s_join, s_chk, s_cre, s_reg, s_xin_a, s_dev_b, s_rf, s_car_save, s_car_restore, s_car_restore0, s_panel_draw, s_pos_fix, s_bots_a, s_bots_b, s_audio, s_snd, s_reverb, s_fm_tab, s_hpart, s_fade, s_eng

.macro SWAPLAYOUT
    mov  eax,[0x715e68]
    push ebx
    lea  edx,[eax+0x40]
    xor  ebx,ebx
.Lsw_\@:
    mov  ecx,[edx+ebx*4]
    xchg ecx,[edx+ebx*4+0x18]
    mov  [edx+ebx*4],ecx
    inc  ebx
    cmp  ebx,6
    jb   .Lsw_\@
    pop  ebx
.endm

# ---- 0x5AA9A7: input manager ctor - create a 2nd XInput controller (user 1). Displaced: xor esi,esi / cmp [ebp+4],ebx
s_xin_a:
    push 0xaa0
    call dword ptr [x_64e911]
    add  esp,4
    test eax,eax
    je   .La_done
    mov  esi,eax
    call dword ptr [x_5ba0b0]
    mov  esi,eax
    mov  eax,[esi]
    mov  edx,[eax+0xd4]
    push 1
    mov  ecx,esi
    call edx
    mov  eax,[esi]
    mov  edx,[eax+0x34]
    push 1
    mov  ecx,esi
    call edx
    mov  ecx,[ebp+4]
    cmp  ecx,4
    jb   .La_small
    mov  ecx,2
    mov  dword ptr [xidx],ecx
    mov  [ebp+ecx*4+0x1c],esi
    jmp  .La_done
.La_small:
    mov  dword ptr [xidx],ecx
    mov  [ebp+ecx*4+0x1c],esi
    add  ecx,1
    mov  [ebp+4],ecx
.La_done:
    call mk_kb2
    xor  esi,esi
    cmp  [ebp+4],ebx
    jmp  dword ptr [x_5aa9ac]

# ---- v40: mk_pad(user) (cdecl, called by diag.c): a hidden XInput controller of XInput user 2 or 3, made with the same calls of the game
# as the 2nd pad in s_xin_a, but NOT put into the input manager (it has room for only 4 devices). Stored in g_hpad[user - 2]; polled by s_poll.
.globl mk_pad, s_poll
mk_pad:
    pushad
    mov  ebx,[esp+36]                # user (2 or 3)
    cmp  ebx,2
    jb   .Lmp_done
    cmp  ebx,3
    ja   .Lmp_done
    cmp  dword ptr [g_hpad+ebx*4-8],0
    jne  .Lmp_done
    push 0xaa0
    call dword ptr [x_64e911]
    add  esp,4
    test eax,eax
    je   .Lmp_done
    mov  esi,eax
    call dword ptr [x_5ba0b0]
    mov  esi,eax
    mov  eax,[esi]
    mov  edx,[eax+0xd4]
    push ebx                         # Init(user)
    mov  ecx,esi
    call edx
    mov  eax,[esi]
    mov  edx,[eax+0x34]
    push ebx                         # XInput user
    mov  ecx,esi
    call edx
    mov  [g_hpad+ebx*4-8],esi
.Lmp_done:
    popad
    ret

# ---- 0x5AAB26 (5 bytes: mov eax,[ebx+0x2c] / test eax,eax), end of the poll loop of the input manager 0x5AAB00 (ebx = manager):
# poll our hidden pads too (vtable+0x14 = poll, thiscall, no arguments), then the displaced code; the flags of "test" stay for the "je" at 0x5AAB2D
s_poll:
    pushad
    mov  ecx,dword ptr [g_hpad]
    test ecx,ecx
    jz   1f
    mov  eax,[ecx]
    call dword ptr [eax+0x14]
1:  mov  ecx,dword ptr [g_hpad+4]
    test ecx,ecx
    jz   2f
    mov  eax,[ecx]
    call dword ptr [eax+0x14]
2:  popad
    mov  eax,[ebx+0x2c]
    test eax,eax
    jmp  dword ptr [x_5aab2b]
x_5aab2b: .long 0x5aab2b

# ---- 0x4697B0: race start, splitscreen player i gets input device i+1 (2nd XInput pad for player 2). Displaced: mov eax,[ecx+0x34] / je
s_dev_b:
    mov  eax,[ecx+0x34]
    jne  .Lb_orig
    pushad
    push dword ptr [esp+0x34]        # slot index ([esp+0x14] before pushad)
    call ms_devpick
    add  esp,4
    mov  dword ptr [g_devpick],eax
    popad
    mov  eax,dword ptr [g_devpick]
.Lb_out:
    jmp  dword ptr [x_4697c1]
.Lb_orig:
    jmp  dword ptr [x_4697b5]

# ---- 0x48AC00: replaces "call 0x4f42a0" (scene render); renders the scene again for every further view (v39: 2..4 views, was 2)
# same stdcall frame: [esp+4]=ctx [esp+8]=cams [esp+0xc]=floats, ret 0xc. View k: layout entries 0 and k swapped, camera/float k first.
s_rf:
    pushad
    push 1
    call diag_mark
    add  esp,4
    popad
    mov  eax,[esp+0xc]
    test eax,eax
    jz   .Lr_nof
    mov  ecx,[eax]
    mov  dword ptr [sflt],ecx
    mov  ecx,[eax+4]
    mov  dword ptr [sflt+4],ecx
    mov  ecx,[eax+8]
    mov  dword ptr [sflt+8],ecx
    mov  ecx,[eax+12]
    mov  dword ptr [sflt+12],ecx
.Lr_nof:
    mov  eax,[esp+8]
    mov  ecx,[eax]
    mov  dword ptr [scam],ecx
    mov  ecx,[eax+4]
    mov  dword ptr [scam+4],ecx
    mov  ecx,[eax+8]
    mov  dword ptr [scam+8],ecx
    mov  ecx,[eax+12]
    mov  dword ptr [scam+12],ecx
    push dword ptr [esp+0xc]
    push dword ptr [esp+0xc]
    push dword ptr [esp+0xc]
    call dword ptr [x_4f42a0]
    pushad
    push 1
    call ms_pass_end
    add  esp,4
    popad
    mov  eax,[0x715e68]
    test eax,eax
    jz   .Lr_done
    mov  ecx,[eax+0x3c]
    cmp  ecx,2
    jl   .Lr_done
    cmp  ecx,4
    jg   .Lr_done
    mov  dword ptr [rf_n],ecx
    mov  dword ptr [rf_k],1
.Lr_loop:
    mov  ecx,dword ptr [rf_k]
    cmp  ecx,dword ptr [rf_n]
    jge  .Lr_done
    cmp  dword ptr [scam+ecx*4],0
    je   .Lr_next
    # cameras / floats of this pass: the saved arrays with entries 0 and k swapped
    mov  eax,dword ptr [scam]
    mov  dword ptr [cam2],eax
    mov  eax,dword ptr [scam+4]
    mov  dword ptr [cam2+4],eax
    mov  eax,dword ptr [scam+8]
    mov  dword ptr [cam2+8],eax
    mov  eax,dword ptr [scam+12]
    mov  dword ptr [cam2+12],eax
    mov  eax,dword ptr [sflt]
    mov  dword ptr [flt2],eax
    mov  eax,dword ptr [sflt+4]
    mov  dword ptr [flt2+4],eax
    mov  eax,dword ptr [sflt+8]
    mov  dword ptr [flt2+8],eax
    mov  eax,dword ptr [sflt+12]
    mov  dword ptr [flt2+12],eax
    mov  eax,dword ptr [cam2]
    mov  edx,dword ptr [cam2+ecx*4]
    mov  dword ptr [cam2],edx
    mov  dword ptr [cam2+ecx*4],eax
    mov  eax,dword ptr [flt2]
    mov  edx,dword ptr [flt2+ecx*4]
    mov  dword ptr [flt2],edx
    mov  dword ptr [flt2+ecx*4],eax
    call swaplay
    pushad
    push dword ptr [rf_k]
    call rf_view
    add  esp,4
    push 2
    call diag_mark
    add  esp,4
    popad
    mov  edx,[esp+0xc]
    mov  eax,offset flt2
    test edx,edx
    jnz  .Lr_f
    xor  eax,eax
.Lr_f:
    push eax
    push offset cam2
    push dword ptr [esp+0xc]
    call dword ptr [x_4f42a0]
    pushad
    mov  eax,dword ptr [rf_k]
    inc  eax
    push eax
    call ms_pass_end
    add  esp,4
    popad
    mov  ecx,dword ptr [rf_k]
    call swaplay
.Lr_next:
    inc  dword ptr [rf_k]
    jmp  .Lr_loop
.Lr_done:
    pushad
    push 3
    call diag_mark
    add  esp,4
    popad
    ret  0xc

# swaplay: ecx = k (1..3): swap layout entries 0 and k (6 dwords each, 0x18 bytes apart). Keeps all registers.
swaplay:
    pushad
    mov  eax,[0x715e68]
    test eax,eax
    jz   2f
    lea  edx,[eax+0x40]
    imul ecx,ecx,0x18
    xor  ebx,ebx
1:  mov  esi,[edx+ebx*4]
    lea  edi,[edx+ecx]
    xchg esi,[edi+ebx*4]
    mov  [edx+ebx*4],esi
    inc  ebx
    cmp  ebx,6
    jb   1b
2:  popad
    ret

# ---- 0x469295 (before the slot memset): remember the car/skin that Lua set for slots 0 and 1. Displaced: push 0xa00
s_car_save:
    mov  eax,[edi+0xb08]
    mov  dword ptr [sv0_car],eax
    mov  eax,[edi+0xb0c]
    mov  dword ptr [sv0_skin],eax
    mov  eax,[edi+0xb58]
    mov  dword ptr [sv_car],eax
    mov  eax,[edi+0xb5c]
    mov  dword ptr [sv_skin],eax
    pushad
    push edi
    call p3_save                     # v39: car / skin / name of slot 2 (player 3)
    add  esp,4
    popad
    NAMELOG 1
    push edx
    lea  eax,[edi+0xae8]
    mov  edx,offset nm0
    call nm_save
    lea  eax,[edi+0xb38]
    mov  edx,offset nm1
    call nm_save
    pop  edx
    push 0xa00
    jmp  dword ptr [x_46929a]

# ---- 0x46931E (mode-9 clone of slot 0 into slot 1): put the saved slot-1 car/skin back. Displaced: mov edx,ecx / mov [ecx+0x24],edi
s_car_restore:
    mov  edx,ecx
    mov  [ecx+0x24],edi
    cmp  dword ptr [sv_car],0
    jne  .Lc1_use
    cmp  dword ptr [sv_skin],0
    je   .Lc1_out
.Lc1_use:
    mov  eax,dword ptr [sv_car]
    mov  [ecx+0x20],eax
    mov  eax,dword ptr [sv_skin]
    mov  [ecx+0x24],eax
.Lc1_out:
    jmp  dword ptr [x_469323]

# ---- 0x4692D6 (slot 0 skin store): in mode 9 put the saved slot-0 car/skin back. Displaced: mov [esi+0x24],eax / mov eax,ebx
s_car_restore0:
    mov  [esi+0x24],eax
    cmp  dword ptr [edi+0x4b0],9
    jne  .Lc0_out
    cmp  dword ptr [sv0_car],0
    jne  .Lc0_use
    cmp  dword ptr [sv0_skin],0
    je   .Lc0_out
.Lc0_use:
    mov  eax,dword ptr [sv0_car]
    mov  [esi+0x20],eax
    mov  eax,dword ptr [sv0_skin]
    mov  [esi+0x24],eax
.Lc0_out:
    mov  eax,ebx
    jmp  dword ptr [x_4692db]

# ---- 0x4DEF96 ("call 0x4ec070": draw the per-player HUD panel object, ecx = object): shift for this player's screen
s_panel_draw:
    push ecx
    mov  eax,[ebp+0xc]
    push offset rect2
    call dword ptr [x_489a20]
    test eax,eax
    jz   .Lp_none
    mov  eax,[0x84665c]
    mov  eax,[eax+0xc]
    mov  dword ptr [tmph],eax
    fld  dword ptr [0x716034]
    fimul dword ptr [rect2+4]
    fidiv dword ptr [tmph]
    fstp dword ptr [shift]
    mov  dword ptr [pflag],1
    jmp  .Lp_go
.Lp_none:
    mov  dword ptr [pflag],0
.Lp_go:
    pop  ecx
    call dword ptr [x_4ec070]
    mov  dword ptr [pflag],0
    ret

# ---- 0x4EC19D ("call 0x4ec7c0": panel layout, stdcall 4 pointers, arg2 = y out): add the screen y offset while a panel is drawn
s_pos_fix:
    cmp  dword ptr [pflag],0
    je   .Lf_plain
    pop  eax
    mov  dword ptr [retsave],eax
    mov  eax,[esp+4]
    mov  dword ptr [arg2],eax
    push offset .Lf_after
    jmp  dword ptr [x_4ec7c0]
.Lf_plain:
    jmp  dword ptr [x_4ec7c0]
.Lf_after:
    mov  eax,dword ptr [arg2]
    fld  dword ptr [eax]
    fadd dword ptr [shift]
    fstp dword ptr [eax]
    jmp  dword ptr [retsave]

# ---- 0x4682C3 ("call 0x469290" = slot builder): in splitscreen add the AI cars (PreRace.NumPlayers: 12 = 2 players + 10 bots, 1 = none)
s_bots_a:
    mov  eax,ebp
    call dword ptr [x_469290]
    NAMELOG 2
    cmp  dword ptr [ebp+0x4b0],9
    jne  .Lbo_ret
    # the builder has finished and has put the profile (Steam) name into slots 0 and 1: write the lobby nicknames back
    push edx
    lea  edx,[ebp+0xae8]
    mov  eax,offset nm0
    call nm_restore
    lea  edx,[ebp+0xb38]
    mov  eax,offset nm1
    call nm_restore
    pop  edx
    NAMELOG 5
    pushad
    push ebp
    call p3_slot                     # v39: slot 2 = player 3 (3-player multiscreen); returns the number of humans
    add  esp,4
    mov  dword ptr [humans],eax
    popad
    mov  eax,dword ptr [0x8494d0]
    xor  eax,1
    and  eax,1
    mov  dword ptr [ebp+0xb6c],eax
    mov  eax,[ebp+0x4e0]
    test eax,eax
    jne  .Lbo_have
    mov  eax,0xc
.Lbo_have:
    sub  eax,dword ptr [humans]
    jle  .Lbo_ret
    mov  ecx,12
    sub  ecx,dword ptr [humans]      # at most 12 cars: 10 bots with 2 players, 9 with 3
    cmp  eax,ecx
    jbe  .Lbo_cap
    mov  eax,ecx
.Lbo_cap:
    push eax
    push ebp
    call dword ptr [x_4693f0]
.Lbo_ret:
    ret

# ---- 0x469459 ("call 0x467770", eax = bot ordinal i = name index).
# v23: no longer shifts the name index in splitscreen. The slot builder 0x4698b0 gives bot i the AI profile
# (driver id ((slot - humans) % 11) + 1, profile = id - 1 = i, which carries the car and skin), so the name must be
# name(i). The former "inc eax" showed name(i+1) over car(i) (e.g. Katie Jackson on Jack Benton's car).
# Kept as a plain pass-through so the hook table stays unchanged.
s_bots_b:
    jmp  dword ptr [x_467770]

# ---------------- pointers into the game ----------------
.balign 4
x_64e911: .long 0x64e911
x_5ba0b0: .long 0x5ba0b0
x_5aa9ac: .long 0x5aa9ac
x_4697c1: .long 0x4697c1
x_4697b5: .long 0x4697b5
x_4f42a0: .long 0x4f42a0
x_46929a: .long 0x46929a
x_469323: .long 0x469323
x_4692db: .long 0x4692db
x_489a20: .long 0x489a20
x_4ec070: .long 0x4ec070
x_4ec7c0: .long 0x4ec7c0
x_469290: .long 0x469290
x_4693f0: .long 0x4693f0
x_467770: .long 0x467770

# ---- player-name helpers. A name is a 16-wchar (0x20 byte) UTF-16 buffer at the start of a player slot (car at +0x20).
# nm_chk: eax = ptr -> eax = 1 if it holds a plausible wide string (1..15 chars >= 0x20, NUL-terminated), else 0. Keeps ecx, edx.
nm_chk:
    push ecx
    push edx
    xor  ecx,ecx
.Lnc_l:
    movzx edx,word ptr [eax+ecx*2]
    test edx,edx
    jz   .Lnc_end
    cmp  edx,0x20
    jb   .Lnc_bad
    inc  ecx
    cmp  ecx,16
    jb   .Lnc_l
    jmp  .Lnc_bad
.Lnc_end:
    test ecx,ecx
    jz   .Lnc_bad
    mov  eax,1
    jmp  .Lnc_ret
.Lnc_bad:
    xor  eax,eax
.Lnc_ret:
    pop  edx
    pop  ecx
    ret

# nm_save: eax = source slot, edx = 32-byte buffer. Copies the name if it looks valid, otherwise marks the buffer empty. Keeps all but eax.
nm_save:
    push ebx
    push ecx
    push eax
    call nm_chk
    test eax,eax
    pop  eax
    jz   .Lns_none
    xor  ecx,ecx
.Lns_l:
    mov  ebx,[eax+ecx*4]
    mov  [edx+ecx*4],ebx
    inc  ecx
    cmp  ecx,8
    jb   .Lns_l
    jmp  .Lns_out
.Lns_none:
    mov  dword ptr [edx],0
.Lns_out:
    pop  ecx
    pop  ebx
    ret

# nm_restore: eax = 32-byte buffer, edx = destination slot. Writes the saved name only if one was saved AND the destination
# also looks like a name field (or is empty), so a wrong layout can never damage other slot data. Keeps all but eax.
nm_restore:
    push ebx
    push ecx
    cmp  word ptr [eax],0
    je   .Lnr_out
    push eax
    mov  eax,edx
    call nm_chk
    test eax,eax
    pop  eax
    jnz  .Lnr_do
    cmp  word ptr [edx],0
    jne  .Lnr_out
.Lnr_do:
    xor  ecx,ecx
.Lnr_l:
    mov  ebx,[eax+ecx*4]
    mov  [edx+ecx*4],ebx
    inc  ecx
    cmp  ecx,8
    jb   .Lnr_l
.Lnr_out:
    pop  ecx
    pop  ebx
    ret

# ---------------- data ----------------
.balign 16
xidx:    .long 0
humans:  .long 2
rf_n:    .long 0
rf_k:    .long 0
g_devpick: .long 0
sv_car:  .long 0
sv_skin: .long 0
sv0_car: .long 0
sv0_skin:.long 0
nm0:     .space 32
nm1:     .space 32
pflag:   .long 0
shift:   .long 0
retsave: .long 0
arg2:    .long 0
tmph:    .long 0
.balign 16
rect2:   .space 16
scam:    .space 16
sflt:    .space 16
cam2:    .space 16
flt2:    .space 16

# ---- 0x48ACFA: call 0x4807E0(ctx,count,cams,flt) -> run audio_fix first (stdcall, callee cleans)
.text
s_audio:
    pushad
    push dword ptr [esp+0x2c]
    push dword ptr [esp+0x2c]
    call audio_fix
    add  esp,8
    popad
    # v47: the sound code of the game keeps per-listener values for at most 2 listeners (sound objects +0x58, read by 0x417A40 for
    # [0x84648C] listeners; 0x4807E0 sets [0x84648C] = count). With 3 views everything went silent, with 4 the player engines.
    # So the game always gets at most 2 cameras here; the FMOD listeners themselves are set by audio_fix.
    cmp  dword ptr [esp+8],2
    jle  1f
    mov  dword ptr [esp+8],2
1:  jmp  dword ptr [x_4807e0]
x_4807e0: .long 0x4807e0

s_snd:
    pushad
    push eax
    call snd_log
    add  esp,4
    popad
    push ecx
    push ebx
    push esi
    mov  esi,eax
    jmp  dword ptr [x_41ae65]
x_41ae65: .long 0x41ae65

.macro FM n
    .balign 32
    pushad
    lea  eax,[esp+0x24]
    push eax
    push \n
    call fmod_log
    add  esp,8
    popad
    jmp  dword ptr [g_fm_orig+\n*4]
.endm
.balign 32
s_fm_tab:
    FM 0
    FM 1
    FM 2
    FM 3
    FM 4
    FM 5
    FM 6
    FM 7
    FM 8
    FM 9
    FM 10
    FM 11

# ---- 0x480707: "call 0x419ef0" (once per race: attach the reverb DSPs to the sound groups). stdcall, 1 arg, callee cleans (ret 4)
# Splitscreen (mode [[0x9298FAC]+0x4B0]==9): enable the audio byte patches (audio_mode(1)) and attach ONLY reverb entry 2 (Generic3).
# Reverb entry 1 (Generic2) silences the engine, entries 0+2 together silence engine and collisions (tests v16/v17).
# Any other mode: audio_mode(0) and the original function, unchanged.
.text
s_reverb:
    pushad
    xor  eax,eax
    mov  ecx,dword ptr ds:0x9298fac
    test ecx,ecx
    jz   .Lrv_m
    cmp  dword ptr [ecx+0x4b0],9
    jne  .Lrv_m
    mov  eax,1
.Lrv_m:
    push eax
    call audio_mode
    add  esp,4
    popad
    mov  eax,dword ptr ds:0x9298fac
    test eax,eax
    jz   .Lrv_orig
    cmp  dword ptr [eax+0x4b0],9
    jne  .Lrv_orig
    # v58: SplitEngineDsp=0 (default): attach no engine DSP at all in split screen (with every human car in its own engine group,
    # the fixed entry 2 could be the DSP of one car and silence it). 2 = the old behaviour (entry 2 only).
    pushad
    call split_dsp_mode
    mov  [esp+28],eax
    popad
    test eax,eax
    jnz  1f
    ret  4
1:
    # straight-line copy of 0x419ef0 for entry 2 (same stack layout as the original)
    push ebx
    mov  ebx,dword ptr [esp+8]
    push ebp
    push esi
    push edi
    lea  edi,[ebx+0x37c]
    mov  esi,dword ptr [edi-0x10c]
    push esi
    mov  eax,0x60845a
    call eax
    cmp  dword ptr [edi-0x104],1
    jne  .Lrv_a
    lea  eax,[esp+0x14]
    push eax
    push esi
    mov  eax,0x608436
    call eax
    fldz
    mov  eax,dword ptr [esp+0x14]
    mov  edx,eax
    add  eax,0x10
    mov  ecx,6
.Lrv_b:
    fst  dword ptr [eax-4]
    add  eax,0x14
    sub  ecx,1
    fst  dword ptr [eax-0x14]
    fst  dword ptr [eax-0x20]
    fst  dword ptr [eax-0x1c]
    fst  dword ptr [eax-0x10]
    jne  .Lrv_b
    push edx
    fstp st(0)
    mov  eax,0x4193e0
    call eax
.Lrv_a:
    mov  esi,dword ptr [edi-0x10c]
    push 1
    push esi
    mov  byte ptr [edi],1
    mov  eax,0x60842a
    call eax
    push 1
    push esi
    mov  eax,0x608424
    call eax
    mov  ecx,dword ptr [edi-0x108]
    push esi
    push ecx
    mov  eax,0x608460
    call eax
    movzx edx,byte ptr [edi+1]
    push edx
    push esi
    mov  eax,0x608424
    call eax
    pop  edi
    pop  esi
    pop  ebp
    mov  byte ptr [ebx+0xc],1
    pop  ebx
    ret  4
.Lrv_orig:
    push 0x419ef0
    ret

# =====================================================================================================
# Player 2 keyboard (hidden 2nd KeyboardController object "KB2"; not in the manager list, so
# Input.GetNumControllers() and every device index of the original code stay unchanged)
# =====================================================================================================
.text
# default keys of KB2 by button id 0..20 (0 = unbound; SKIPMUSIC/PLAYERLIST/START/SELECT/X stay unbound)
p2keys: .byte 78,77,0,73,80,79,0,0,0,0,85,74,72,75,0,0,0,0,84,89,0
.balign 4
mk_kb2:
    pushad
    push 0x7f0
    call dword ptr [x_64e911]
    add  esp,4
    test eax,eax
    jz   .Lk_done
    mov  esi,eax
    call dword ptr [x_5ae780]          # ctor (this = esi)
    mov  esi,eax
    mov  dword ptr [esi+8],0x32424B32  # unique GUID -> own action map file Savegame\am<GUID>.dat
    mov  dword ptr [esi+0xc],0x5F50325F
    mov  dword ptr [esi+0x10],0x4F554C46
    mov  dword ptr [esi+0x14],0x21544655
    mov  eax,[esi]
    mov  edx,[eax+0xd4]
    push 0
    mov  ecx,esi
    call edx                           # Init(0): loads the map file or builds + saves the defaults
    # fresh (= defaults of player 1 were created)? then install the player 2 defaults
    cmp  dword ptr [esi+0x688+10*16],38
    jne  .Lk_reg
    cmp  dword ptr [esi+0x688+11*16],40
    jne  .Lk_reg
    cmp  dword ptr [esi+0x688+12*16],37
    jne  .Lk_reg
    cmp  dword ptr [esi+0x688+13*16],39
    jne  .Lk_reg
    xor  ebx,ebx
.Lk_fill:
    movzx eax,byte ptr [p2keys+ebx]
    mov  edx,ebx
    shl  edx,4
    mov  [esi+edx+0x688],eax
    mov  dword ptr [esi+edx+0x68c],0
    push ebx
    mov  eax,ebx
    mov  ecx,esi
    call dword ptr [x_5ade90]
    pop  ebx
    inc  ebx
    cmp  ebx,21
    jb   .Lk_fill
    mov  edi,esi
    call dword ptr [x_5ae240]          # save (this = edi)
.Lk_reg:
    mov  dword ptr [g_kb2],esi
.Lk_done:
    popad
    ret

# ---- Lua wrappers: run the original Input.* handler with manager slot 0 temporarily = KB2
.macro WRAP name, slot
\name:
    push esi
    push edi
    mov  eax,dword ptr [g_kb2]
    test eax,eax
    jz   .Lw_none_\@
    mov  esi,dword ptr ds:0x9299028
    mov  edi,[esi+0x1c]
    mov  [esi+0x1c],eax
    push dword ptr [esp+0xc]
    call dword ptr [\slot]
    add  esp,4
    mov  esi,dword ptr ds:0x9299028
    mov  [esi+0x1c],edi
    pop  edi
    pop  esi
    ret
.Lw_none_\@:
    xor  eax,eax
    pop  edi
    pop  esi
    ret
.endm
WRAP w_name2, x_4d1590
WRAP w_rbeg2, x_4d1650
WRAP w_remp2, x_4d16d0
WRAP w_rend2, x_4d1770
WRAP w_save2, x_4d1a30
WRAP w_rset2, x_4d1a90


# ---- Lua: Input.GetMonitorCount() -> number of monitors; Input.SetMultiScreen(0/1); Input.GetMultiScreenStatus() -> g_ms_status
# (C functions of the Lua state: [esp+4] = L, return number of results; lua_pushnumber = 0x633550 (cdecl, L then float))
w_getmon:
    call ms_monitors
    push eax
    fild dword ptr [esp]
    fstp dword ptr [esp]
    push dword ptr [esp+8]
    call dword ptr [x_633550]
    add  esp,8
    mov  eax,1
    ret
w_getmst:
    mov  eax,dword ptr [g_ms_status]
    push eax
    fild dword ptr [esp]
    fstp dword ptr [esp]
    push dword ptr [esp+8]
    call dword ptr [x_633550]
    add  esp,8
    mov  eax,1
    ret
w_setms:
    mov  eax,[esp+4]
    sub  esp,8
    mov  [esp],eax
    mov  dword ptr [esp+4],1
    mov  eax,esp
    call dword ptr [x_5db370]
    add  esp,8
    push eax
    call ms_set
    add  esp,4
    xor  eax,eax
    ret
# Input.GetMultiScreen() -> 1 when multiscreen mode (player 2 on the 2nd monitor) was chosen
w_getms:
    call ms_is_multi
    push eax
    fild dword ptr [esp]
    fstp dword ptr [esp]
    push dword ptr [esp+8]
    call dword ptr [x_633550]
    add  esp,8
    mov  eax,1
    ret
# Input.GetP2Button() -> 1 once per press of player 2's "choose my car" button (pad Y / key C), else 0
w_getp2:
    call ms_p2_press
    push eax
    fild dword ptr [esp]
    fstp dword ptr [esp]
    push dword ptr [esp+8]
    call dword ptr [x_633550]
    add  esp,8
    mov  eax,1
    ret
# v40 Lua: Input.GetConfirmDevice() -> 0 keyboard, 1..4 pad, -1 none; Input.GetDisplayKey() -> 0, 1, 2
w_getcf:
    call ms_confirm_dev
    push eax
    fild dword ptr [esp]
    fstp dword ptr [esp]
    push dword ptr [esp+8]
    call dword ptr [x_633550]
    add  esp,8
    mov  eax,1
    ret
w_getdk:
    call ms_display_key
    push eax
    fild dword ptr [esp]
    fstp dword ptr [esp]
    push dword ptr [esp+8]
    call dword ptr [x_633550]
    add  esp,8
    mov  eax,1
    ret
# v43: Input.SetDriverLook(slot, type * 256 + skin)
w_setdl:
    call luaargs2
    push edx
    push eax
    call ms_set_drv
    add  esp,8
    xor  eax,eax
    ret
# ---- 0x4696BC (12 bytes: mov [ebx+0x2a4],ecx / mov [ebx+0x2a8],eax): driver of a human player (ebx = player, ebp = ctx, edi = slot+0x34)
s_drv:
    mov  [ebx+0x2a4],ecx
    mov  [ebx+0x2a8],eax
    pushad
    push edi
    push ebp
    push ebx
    call drv_fix                     # v43: players 3/4 get the driver of a bot that is not in the race
    add  esp,12
    popad
    jmp  dword ptr [x_4696c8]
x_4696c8: .long 0x4696c8
# v42: Input.GetLobbyState(k)
w_getls:
    mov  eax,[esp+4]
    sub  esp,8
    mov  [esp],eax
    mov  dword ptr [esp+4],1
    mov  eax,esp
    call dword ptr [x_5db370]
    add  esp,8
    push eax
    call ms_lobby_state
    add  esp,4
    push eax
    fild dword ptr [esp]
    fstp dword ptr [esp]
    push dword ptr [esp+8]
    call dword ptr [x_633550]
    add  esp,8
    mov  eax,1
    ret
# two number arguments of a Lua C function: eax = argument 1, edx = argument 2 (via the engine's number reader 0x5db370, as w_setms)
luaargs2:
    push ebx
    mov  ebx,[esp+12]                # L ([esp+4] of the wrapper; +4 return of luaargs2, +4 ebx)
    sub  esp,8
    mov  [esp],ebx
    mov  dword ptr [esp+4],2
    mov  eax,esp
    call dword ptr [x_5db370]
    mov  dword ptr [la2],eax
    mov  [esp],ebx
    mov  dword ptr [esp+4],1
    mov  eax,esp
    call dword ptr [x_5db370]
    add  esp,8
    mov  edx,dword ptr [la2]
    pop  ebx
    ret
# Input.SetPlayers(n, mask: bit k = player k+1 on monitor 2)
w_setpl:
    call luaargs2
    push edx
    push eax
    call ms_set_players
    add  esp,8
    xor  eax,eax
    ret
# Input.SetClaim(player 0..3, device code)
w_setcl:
    call luaargs2
    push edx
    push eax
    call ms_set_claim
    add  esp,8
    xor  eax,eax
    ret
# Input.SetLobbyInput(mode, player 0..3)
w_setli:
    call luaargs2
    push edx
    push eax
    call ms_set_lin
    add  esp,8
    xor  eax,eax
    ret
.balign 4
la2: .long 0
# Input.SetMenuMirror(0/1): mirror the menu to the 2nd monitor (lobby of multiscreen mode)
w_setmir:
    mov  eax,[esp+4]
    sub  esp,8
    mov  [esp],eax
    mov  dword ptr [esp+4],1
    mov  eax,esp
    call dword ptr [x_5db370]
    add  esp,8
    push eax
    call ms_menu_set
    add  esp,4
    xor  eax,eax
    ret


# ---- 0x4F4325 (7 bytes: sub eax,2 / jne +2 / fadd st,st): the game doubles the camera aspect for 2 screens because it assumes
# a top/bottom split. In multiscreen mode both views are full screen, so no doubling. (eax = number of screens, st0 = width)
s_aspect:
    cmp  dword ptr [g_ms_act],0
    jne  2f
    sub  eax,2
    jne  1f
    fadd st(0),st(0)
1:  ret
# v39 multiscreen: the aspect is doubled only for a view that is half of its monitor (3 players)
2:  sub  eax,2
    cmp  dword ptr [g_ms_curhalf],0
    je   1b
    fadd st(0),st(0)
    ret


# ---- 0x489873 (call 0x4dee00 = the whole HUD of one player, stdcall(hud, player) ret 8): in multiscreen the HUD of player 2 is drawn into its own target
s_hud:
    pushad
    push dword ptr [esp+0x28]
    call ms_panel_begin
    add  esp,4
    popad
    push dword ptr [esp+8]
    push dword ptr [esp+8]
    call dword ptr [x_4dee00]
    pushad
    push dword ptr [esp+0x28]
    call ms_panel_end
    add  esp,4
    popad
    ret  8

# ---- 0x4CA6E9 (6 bytes: push ebx / mov eax,0x6e894c): register the *2 functions in the Lua table "Input"
s_reg:
    push offset w_getmon
    mov  eax,offset n_getmon
    call dword ptr [x_5db640]
    push offset w_setms
    mov  eax,offset n_setms
    call dword ptr [x_5db640]
    push offset w_getmst
    mov  eax,offset n_getmst
    call dword ptr [x_5db640]
    push offset w_setmir
    mov  eax,offset n_setmir
    call dword ptr [x_5db640]
    push offset w_getp2
    mov  eax,offset n_getp2
    call dword ptr [x_5db640]
    push offset w_getms
    mov  eax,offset n_getms
    call dword ptr [x_5db640]
    push offset w_getcf
    mov  eax,offset n_getcf
    call dword ptr [x_5db640]
    push offset w_getdk
    mov  eax,offset n_getdk
    call dword ptr [x_5db640]
    push offset w_setpl
    mov  eax,offset n_setpl
    call dword ptr [x_5db640]
    push offset w_setcl
    mov  eax,offset n_setcl
    call dword ptr [x_5db640]
    push offset w_setli
    mov  eax,offset n_setli
    call dword ptr [x_5db640]
    push offset w_getls
    mov  eax,offset n_getls
    call dword ptr [x_5db640]
    push offset w_setdl
    mov  eax,offset n_setdl
    call dword ptr [x_5db640]
    push offset w_name2
    mov  eax,offset n_name2
    call dword ptr [x_5db640]
    push offset w_rbeg2
    mov  eax,offset n_rbeg2
    call dword ptr [x_5db640]
    push offset w_remp2
    mov  eax,offset n_remp2
    call dword ptr [x_5db640]
    push offset w_rend2
    mov  eax,offset n_rend2
    call dword ptr [x_5db640]
    push offset w_save2
    mov  eax,offset n_save2
    call dword ptr [x_5db640]
    push offset w_rset2
    mov  eax,offset n_rset2
    call dword ptr [x_5db640]
    push ebx
    mov  eax,0x6e894c
    jmp  dword ptr [x_4ca6ef]

# ---- 0x46C010 (replaces the whole function, ret 4; ecx=ctx, eax=device, [esp+4]=slot): bind a device to a player slot
# same as the v20 version, plus: a 2nd press on the keyboard (device 0) binds the next player to KB2
s_join:
    cmp  dword ptr [ecx+0x4b0],9
    jne  .Lj_ret
    push eax
    push ecx
    push ecx
    call join_claims                 # v40: devices claimed in the lobby: bind every player at once, screen done
    add  esp,4
    test eax,eax
    pop  ecx
    pop  eax
    jnz  .Lj_ret
    cmp  eax,4
    jb   .Lj_ok
    xor  eax,eax
.Lj_ok:
    cmp  dword ptr [ecx+eax*4+0x2854],0
    je   .Lj_bind
    test eax,eax
    jnz  .Lj_dup
    mov  edx,dword ptr [g_kb2]
    test edx,edx
    jz   .Lj_dup
    cmp  dword ptr [g_j2],0
    jne  .Lj_dup
    mov  dword ptr [g_j2],1
    mov  eax,edx
    jmp  .Lj_set
.Lj_dup:
    sub  dword ptr [ecx+0x2834],1
.Lj_ret:
    ret  4
.Lj_bind:
    inc  dword ptr [ecx+eax*4+0x2854]
    test eax,eax
    jnz  .Lj_b2
    mov  dword ptr [g_j2],0
.Lj_b2:
    mov  edx,dword ptr ds:0x9299028
    mov  eax,[edx+eax*4+0x1c]
.Lj_set:
    mov  ecx,[ecx+0x2820]
    mov  edx,[ecx+0x20]
    mov  ecx,[esp+4]
    mov  ecx,[edx+ecx*4]
    mov  [ecx+0x284],eax
    ret  4

# ---- 0x465B5C (7 bytes: cmp [ebx+esi*4+0x2854],edi): "start pressed on device esi" in mode 9.
# the original drops it when the device already joined; let a 2nd keyboard press through while KB2 is still free
s_chk:
    test esi,esi
    jne  .Lc_o
    cmp  dword ptr [g_kb2],0
    je   .Lc_o
    cmp  dword ptr [g_j2],0
    jne  .Lc_o
    cmp  dword ptr [ebx+0x2854],1
    jne  .Lc_o
    jmp  dword ptr [x_465b6e]
.Lc_o:
    cmp  dword ptr [ebx+esi*4+0x2854],edi
    jmp  dword ptr [x_465b63]

# ---- 0x4697F3 (6 bytes: mov [esi+0x284],edi) at car creation: player 2 gets KB2 only if player 1 is on the keyboard too
s_cre:
    cmp  dword ptr [ebx+0x4b0],9
    jne  .Ls_st
    pushad
    push dword ptr [esp+0x38]        # slot ([esp+0x18] at the hook)
    call cre_dev                     # v40: device claimed in the lobby by this player, 0 = none
    add  esp,4
    mov  dword ptr [cre_d],eax
    popad
    cmp  dword ptr [cre_d],0
    je   .Ls_old
    mov  edi,dword ptr [cre_d]
    jmp  .Ls_st
.Ls_old:
    mov  edx,dword ptr ds:0x9299028
    mov  edx,[edx+0x1c]
    cmp  dword ptr [esp+0x18],0
    jne  .Ls_p1
    xor  eax,eax
    cmp  edi,edx
    sete al
    mov  dword ptr [g_p0kbd],eax
    jmp  .Ls_st
.Ls_p1:
    cmp  edi,edx
    jne  .Ls_st
    cmp  dword ptr [g_p0kbd],0
    je   .Ls_st
    mov  eax,dword ptr [g_kb2]
    test eax,eax
    jz   .Ls_st
    mov  edi,eax
.Ls_st:
    mov  [esi+0x284],edi
    jmp  dword ptr [x_4697f9]

.balign 4
x_5ae780: .long 0x5ae780
x_4dee00: .long 0x4dee00
x_5ade90: .long 0x5ade90
x_5ae240: .long 0x5ae240
x_5db640: .long 0x5db640
x_633550: .long 0x633550
x_5db370: .long 0x5db370
n_getmon: .asciz "GetMonitorCount"
n_setms: .asciz "SetMultiScreen"
n_getmst: .asciz "GetMultiScreenStatus"
n_setmir: .asciz "SetMenuMirror"
n_getp2: .asciz "GetP2Button"
n_getms: .asciz "GetMultiScreen"
n_getcf: .asciz "GetConfirmDevice"
n_getdk: .asciz "GetDisplayKey"
n_setpl: .asciz "SetPlayers"
n_setcl: .asciz "SetClaim"
n_setli: .asciz "SetLobbyInput"
n_getls: .asciz "GetLobbyState"
n_setdl: .asciz "SetDriverLook"
x_4ca6ef: .long 0x4ca6ef

# ---- 0x5dbfc0: the engine's luaL_loadfile (edi = lua state, stdcall(filename, flags, x) ret 0xc), overwritten: mov eax,[esp+4] / sub esp,0x35c
# The engine reads scripts only from BFS archives. ss_find (diag.c) maps the request to a loose file (data\splitscreen\...), the text is compiled
# by the engine's own luaL_loadbuffer (eax = lua state, edi = chunk name, stack: buffer, size; ret 8). Not ours: run the displaced code as before.
s_loadfile:
    pushad                              # [esp]=edi ... [esp+28]=eax, return address at +32, filename at +36
    push dword ptr [esp+36]
    call ss_find
    add  esp,4
    test eax,eax
    jz   1f
    push dword ptr [g_ss_size]
    push eax
    mov  eax,[esp+8]                    # lua state (saved edi)
    mov  edi,offset g_ss_name
    call dword ptr [x_5dc110]
    mov  [esp+28],eax                   # result (0 = ok) for our caller
    call ss_done
    popad
    ret  0xc
1:  popad
    mov  eax,[esp+4]
    sub  esp,0x35c
    jmp  dword ptr [x_5dbfca]
x_5dc110: .long 0x5dc110
x_5dbfca: .long 0x5dbfca
x_4d1590: .long 0x4d1590
x_4d1650: .long 0x4d1650
x_4d16d0: .long 0x4d16d0
x_4d1770: .long 0x4d1770
x_4d1a30: .long 0x4d1a30
x_4d1a90: .long 0x4d1a90
x_465b6e: .long 0x465b6e
x_465b63: .long 0x465b63
x_4697f9: .long 0x4697f9
n_name2: .asciz "GetButtonName2"
n_rbeg2: .asciz "RemapBegin2"
n_remp2: .asciz "Remap2"
n_rend2: .asciz "RemapEnd2"
n_save2: .asciz "SaveActionMap2"
n_rset2: .asciz "ResetActionMap2"
.balign 4
g_kb2:   .long 0
cre_d:   .long 0
g_j2:    .long 0
g_p0kbd: .long 0


# ======== v30: HUD in split screen / multiscreen ========
# ---- 0x4DEF2E (6 bytes: mov ecx,[0x9298fc0]) in the HUD of one player (0x4DEE00, [ebp+0xc] = player), derby only: the floating damage
# indicators above the cars were projected with the camera of view 0 for both players. Take the camera of the view of THIS player
# (view k <-> layout entry k; entry 1 player at [layout+0x68]). Result in esi as the original code, continue at 0x4DEF47.
s_dicam:
    mov  ecx,dword ptr [0x9298fc0]
    mov  edx,[ecx+4]
    xor  eax,eax
    mov  ecx,dword ptr [0x715e68]
    test ecx,ecx
    jz   1f
    mov  esi,[ecx+0x3c]
    cmp  esi,2
    jl   1f
    cmp  esi,4
    jg   1f
    push ebx
    push edi
    mov  ebx,1                       # v39: views 1..n-1 (was: only view 1 with exactly 2 views)
3:  cmp  ebx,esi
    jge  4f
    mov  edi,ebx
    imul edi,edi,0x18
    mov  edi,[ecx+edi+0x50]
    cmp  edi,[ebp+0xc]
    jne  5f
    mov  edi,[edx+ebx*4]
    cmp  edi,0x10000
    jb   5f
    mov  eax,ebx
    jmp  6f
5:  inc  ebx
    jmp  3b
4:  xor  eax,eax
6:  pop  edi
    pop  ebx
1:  mov  eax,[edx+eax*4]
    mov  eax,[eax+4]
    xor  esi,esi
    test eax,eax
    jz   2f
    lea  esi,[eax+0x20]
2:  jmp  dword ptr [x_4def47]

# ---- 0x4E7E12 (6 bytes: mov edi,[edi+0x2c4]) in 0x4E7830 (stdcall(hud, player, f)): the screen point of a damage indicator is mapped to
# the whole virtual screen; map it into the rectangle of this player (dimap in diag.c). x at [esp+0x44], y at [esp+0x40].
s_dimap:
    pushad
    push esi
    push dword ptr [ebp+8]
    push dword ptr [ebp+0xc]
    lea  eax,[esp+0x70]
    push eax
    lea  eax,[esp+0x78]
    push eax
    call dimap
    add  esp,20
    popad
    mov  edi,[edi+0x2c4]
    ret

# ---- 0x4DEECA (6 bytes: sete dl / cmp eax,5): HUD "split screen" flag ([esp+0x74] in 0x4DEE00). In multiscreen every player has a whole
# screen, so the normal HUD is used (minimap, normal meter, ...).
s_ssf1:
    sete dl
    cmp  dword ptr [g_ms_act],0
    je   1f
    push eax
    push ecx
    push dword ptr [ebp+0xc]         # player of this HUD
    call ms_half                     # v39: split HUD only for a player whose view is half of a monitor (0 in the 2-player multiscreen)
    add  esp,4
    mov  edx,eax
    pop  ecx
    pop  eax
1:  cmp  eax,5
    ret

# ---- 0x4E3F7B (5 bytes: sete cl / push ebp / push esi): the same flag in 0x4E3F20
s_ssf2:
    sete cl
    cmp  dword ptr [g_ms_act],0
    je   1f
    push eax
    push edx
    push dword ptr [esp+0x30]        # player ([esp+0x28] at the hook: after sub esp,0x1c and push ebx)
    call ms_half
    add  esp,4
    mov  ecx,eax
    pop  edx
    pop  eax
1:  push ebp
    push esi
    jmp  dword ptr [x_4e3f80]

# ---- 0x4E0924 (11 bytes: cmp [esp+0x74],0 / jne 0x4E09C3): the minimap is skipped in split screen. Let split_map_ok decide
# (derby, the player(s) chosen by SplitMap in multiscreen.ini; it also fits the map into the player's half). esi = player.
s_map:
    cmp  dword ptr [esp+0x74],0
    je   2f
    pushad
    push dword ptr [esp+0xa8]
    push esi
    call split_map_ok
    add  esp,8
    mov  [esp+28],eax
    popad
    test eax,eax
    jz   3f
2:  jmp  dword ptr [x_4e092f]
3:  jmp  dword ptr [x_4e09c3]

# ---- 0x4E09BA (call 0x4F0F40 = draw the minimap, stdcall): afterwards restore the map offset/size changed by split_map_ok
s_mapcall:
    pushad
    push esi
    push eax
    call map_log
    add  esp,8
    popad
    pop  dword ptr [mc_ret]
    call dword ptr [x_4f0f40]
    pushad
    call split_map_end
    popad
    push dword ptr [mc_ret]
    ret

# ---- 0x4E6EA0 (6 bytes: sub esp,0x8c), DIAG build only: log the damage bar of each HUD (dbar_log). eax = hud, [esp+4] = state, [esp+8] = x,y
s_dbar:
    pushad
    push eax
    push dword ptr [esp+0x28]
    lea  ecx,[esp+0x30]
    push ecx
    call dbar_log
    add  esp,12
    popad
    sub  esp,0x8c
    jmp  dword ptr [x_4e6ea6]

# ---- 0x4DEF56 (call 0x4E7830 = damage indicators of one HUD, stdcall(hud, player, f) ret 0xC; esi = camera): in split screen the
# indicators are scaled (size and their offset above the car) to the height of the player's half (di_begin / di_end in diag.c)
s_dicall:
    pop  dword ptr [di_ret]
    pushad
    push dword ptr [esp+0x24]
    call di_begin
    add  esp,4
    popad
    call dword ptr [x_4e7830]
    pushad
    call di_end
    popad
    push dword ptr [di_ret]
    ret

# ---- 0x4E8279 (call 0x4D9C70 = draw one indicator sprite, thiscall, 5 stack args, ret 0x14; [esp] = x, [esp+4] = y): skip it when
# its top edge is outside the vertical range of the player's half (di_visible), so nothing lands in the other player's half
s_didraw:
    pushad
    push dword ptr [esp+0x28]
    call di_visible
    add  esp,4
    mov  [esp+28],eax
    popad
    test eax,eax
    jz   1f
    jmp  dword ptr [x_4d9c70]
1:  ret  0x14

# ---- 0x4B16F7 (call 0x4B1DF0 = draw the FINISH logo of one player in his rectangle, stdcall 5 args): in multiscreen draw it into
# player 2's own target when it is player 2's logo ([[ebp+0xc]] = player), like his HUD
s_fincall:
    pop  dword ptr [fin_ret]
    pushad
    mov  eax,[ebp+0xc]
    push dword ptr [eax]
    call ms_panel_begin
    add  esp,4
    popad
    call dword ptr [x_4b1df0]
    pushad
    mov  eax,[ebp+0xc]
    push dword ptr [eax]
    call ms_panel_end
    add  esp,4
    popad
    push dword ptr [fin_ret]
    ret

.balign 4
fin_ret: .long 0
x_4b1df0: .long 0x4b1df0
di_ret:  .long 0
x_4e7830: .long 0x4e7830
x_4d9c70: .long 0x4d9c70
mc_ret:  .long 0
x_4def47: .long 0x4def47
x_4e3f80: .long 0x4e3f80
x_4e092f: .long 0x4e092f
x_4e09c3: .long 0x4e09c3
x_4f0f40: .long 0x4f0f40
x_4e6ea6: .long 0x4e6ea6

# ---- v51: 0x4EE080 (9 bytes: sub esp,0x20 / cmp ecx,0x200): emit HUD particles (nitro flames), args (system, owner, *pos, *vec, flag),
# ecx = count. hfx_emit moves the position into the quarter of the player (one screen, 3-4 players) or drops the emission (count 0).
s_hpart:
    pushad
    push dword ptr [esp+0x2c]        # pos ([esp+0xc] before pushad)
    call hfx_emit
    add  esp,4
    test eax,eax
    popad
    jnz  1f
    xor  ecx,ecx
1:  sub  esp,0x20
    cmp  ecx,0x200
    jmp  dword ptr [x_4ee089]
x_4ee089: .long 0x4ee089

# ---- v52: 0x489768 (8 bytes: lea ecx,[ebx+ecx*8+0x40] / fst [esp+0x28]): rectangle of the "viewport fade" (reset flash) of layout
# entry esi; fade_rect may give another rectangle (quarter of the player, or empty for a view on monitor 2)
s_fade:
    lea  ecx,[ebx+ecx*8+0x40]
    fst  dword ptr [esp+0x28]
    pushad
    push esi
    push ecx
    call fade_rect
    add  esp,8
    mov  [esp+24],eax
    popad
    jmp  dword ptr [x_489770]
x_489770: .long 0x489770

# ---- v56: 0x41AD06 (5 bytes: mov edi,0x6DC9A8 "PLR_ENG"): channel group name of a human car's engine; eng_group_name gives every human
# car its own group (PLR_ENG, PLR_EN2, ...)
s_eng:
    pushad
    call eng_group_name
    mov  [esp+28],eax
    popad
    mov  edi,eax
    jmp  dword ptr [x_41ad0b]
x_41ad0b: .long 0x41ad0b

# ======== v61: frag derby (deathmatch derby) in split screen / multiscreen with the rules of the network game ========
# The game decides "network rules or single player rules" for the frag derby with "cmp [ctx+0x4B0],5" (game mode 5 = online).
# At these 8 places the original 7-byte compare is replaced by a jump to FNET: the compare is done as before; when it is not mode 5,
# fragnet_on(site) (diag.c) says whether this is a split screen frag derby (mode 9, rules 3, derby type 3, FragDerbyOnline=1 in
# multiscreen.ini). Then ZF is set as if the mode were 5, so the following je / jne takes the branch of the network game.
# Only branches that do not touch any network object were chosen (checked in the disassembly):
#   1 0x48F117 (edx)  wrecked: no life is taken away, the player is never eliminated        (je)
#   2 0x48F245 (eax)  reset / suicide: no score penalty (FragScore_ResetCost)               (je)
#   3 0x48F41C (edx)  no extra lives (SinglePlayer_ExtraLifeA/B/C)                          (je)
#   4 0x4904D4 (eax)  no "all humans out of lives" end of the race                          (je)
#   5 0x490B75 (eax)  time limit at the race (re)start = Laps * 60000 ms                     (jne)
#   6 0x490C29 (ecx)  time limit when the score manager is set up = Laps * 60000 ms          (jne, a mov follows)
#   7 0x4BA5C4 (eax)  derby results tab: the network results (list, winner, awards)         (jne after push / fstp)
#   8 0x4DC194 (ecx)  HUD: Data.Overlay.HUD.FragDerbyOnline instead of ...FragDerby (lives)   (jne)
# The flags are made by "cmp" only; pushad / popad keep every register (eax holds ctx at several sites).
.globl s_fn1, s_fn2, s_fn3, s_fn4, s_fn5, s_fn6, s_fn7, s_fn8
.macro FNET name, reg, back, site
\name:
    cmp  dword ptr [\reg+0x4b0],5
    je   1f
    pushad
    push \site
    call fragnet_on
    add  esp,4
    mov  dword ptr [fn_res],eax
    popad
    cmp  dword ptr [fn_res],1
1:  jmp  dword ptr [\back]
.endm
FNET s_fn1, edx, x_48f11e, 1
FNET s_fn2, eax, x_48f24c, 2
FNET s_fn3, edx, x_48f423, 3
FNET s_fn4, eax, x_4904db, 4
FNET s_fn5, eax, x_490b7c, 5
FNET s_fn6, ecx, x_490c30, 6
FNET s_fn7, eax, x_4ba5cb, 7
FNET s_fn8, ecx, x_4dc19b, 8
.balign 4
fn_res:   .long 0
x_48f11e: .long 0x48f11e
x_48f24c: .long 0x48f24c
x_48f423: .long 0x48f423
x_4904db: .long 0x4904db
x_490b7c: .long 0x490b7c
x_490c30: .long 0x490c30
x_4ba5cb: .long 0x4ba5cb
x_4dc19b: .long 0x4dc19b
