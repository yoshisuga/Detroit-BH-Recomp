#!/bin/bash
cd "$(dirname "$0")/../.."; export PATH="$PWD/.venv/bin:$PATH"
(nice make -s -j11 build && make -s package) > logs/build2.log 2>&1 || { grep -E "error|Undefined|\"_" -A2 logs/build2.log | head -30; exit 1; }
