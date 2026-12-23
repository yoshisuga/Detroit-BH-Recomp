#!/bin/bash
cd "$(dirname "$0")/../.."; .venv/bin/python framework/win64/tools/recomp64.py build/DetroitBecomeHuman.exe gen --native native.txt --patches patches.txt > logs/gen2.log 2>&1; grep -iE "translated|patch|error" logs/gen2.log
