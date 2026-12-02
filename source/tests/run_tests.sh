#!/bin/sh
# Checks without the game (Linux, gcc with -m32). Run from the folder "source".
#  1. the FNET stub of payload.s (v61) as a 32-bit program: ZF for mode 5 / 9, rules, derby type, switch; eax kept. Exit code 0 = ok.
#  2. Lua syntax of lobby.bed and of the appended blocks (tools/luacheck.py; joined with the originals if ORIG=<folder of original scripts>).
set -e
cd "$(dirname "$0")"
gcc -m32 -ffreestanding -nostdlib -static -fno-pie -no-pie -o /tmp/test_fnet test_fnet.c test_fnet.s
/tmp/test_fnet && echo "FNET stub: 8 cases ok"
cd ../..
python3 tools/build_patch.py
python3 tools/luacheck.py data/splitscreen/lobby.bed tools/append/*.bed
if [ -n "$ORIG" ]; then
  mkdir -p /tmp/ucss_joined
  for f in tools/append/*.bed; do n=$(basename "$f"); tr -d '\r' < "$ORIG/$n" > "/tmp/ucss_joined/$n"; printf '\n' >> "/tmp/ucss_joined/$n"; cat "$f" >> "/tmp/ucss_joined/$n"; done
  python3 tools/luacheck.py /tmp/ucss_joined/*.bed
fi
