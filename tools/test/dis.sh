#!/bin/bash
# Disassemble N bytes of the build's exe: dis.sh <address> [bytes, hex or decimal]
cd "$(dirname "$0")/../.." || exit 1
objdump -d --no-show-raw-insn --start-address=0x$1 --stop-address=$((0x$1 + ${2:-0x100})) build/DetroitBecomeHuman.exe | tail -n +7 | tr -s ' \t' ' ' | sed 's/<\.text[^>]*>//'
