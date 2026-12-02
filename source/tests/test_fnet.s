# Test of the v61 FNET hook stub (same macro as in src/payload.s), used by run_tests.sh
.intel_syntax noprefix
.text
.globl run_stub
# int run_stub(u32 ctx): eax=ctx, then the FNET stub for reg eax; returns ZF as 0/1, and checks eax is preserved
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
run_stub:
    push ebx
    mov  eax,[esp+8]
    mov  ebx,eax
    jmp  stub
FNET stub, eax, backp, 5
after:
    sete cl
    movzx ecx,cl
    cmp  eax,ebx          # eax must be unchanged
    je   2f
    mov  ecx,99
2:  mov  eax,ecx
    pop  ebx
    ret
.data
backp: .long after
fn_res: .long 0
