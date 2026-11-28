# import thunks (callee side of stdcall; the C code calls these) and the proxy exports of d3d9.dll
.intel_syntax noprefix
.text
.macro IMP name
.globl \name
\name:
    jmp dword ptr [iat_\name]
.endm
IMP VirtualProtect
IMP FlushInstructionCache
IMP GetCurrentProcess
IMP GetSystemDirectoryA
IMP LoadLibraryA
IMP GetProcAddress
IMP MessageBoxA
IMP CreateFileA
IMP WriteFile
IMP VirtualAlloc
IMP GetAsyncKeyState
IMP GetForegroundWindow
IMP GetSystemMetrics
IMP SetWindowPos
IMP SetWindowLongA
IMP GetPrivateProfileIntA
IMP CreateWindowExA
IMP ShowWindow
IMP DestroyWindow
IMP GetDC
IMP ReleaseDC
IMP EnumDisplayMonitors
IMP GetMonitorInfoA
IMP StretchDIBits
IMP CreateSolidBrush
IMP SetBkMode
IMP SetTextColor
IMP CreateFontA
IMP SelectObject
IMP DeleteObject
IMP FillRect
IMP DrawTextA

# one forwarding thunk per d3d9.dll export (g_real[] is filled in DllMain with the addresses in the system d3d9.dll)
.macro EXP idx
.globl exp_\idx
exp_\idx:
    jmp dword ptr [g_real+4*\idx]
.endm
EXP 0
EXP 1
EXP 2
EXP 3
EXP 4
EXP 5
EXP 6
EXP 7
EXP 8
EXP 9
.globl exp_10
exp_10:
    jmp hook_Direct3DCreate9
EXP 11
EXP 12
EXP 13
EXP 14
