#!/bin/bash
# Adds up the [hitch] lines of a log (src/hitches.c): hitches.sh <log.txt>
python3 -I - "$1" <<'P'
import re,sys
t=[0]*11
for l in open(sys.argv[1],errors='replace'):
    if 'shaders]' in l and '] at ' not in l: print(l.strip())
    m=re.search(r'(\d+) of (\d+) frames long, worst (\d+) ms; (\d+) pipelines, (\d+) slow, (\d+) ms.*libraries (\d+), (\d+) slow, (\d+) ms; states (\d+), (\d+) slow',l)
    if m:
        for i,v in enumerate(m.groups()): t[i]=max(t[i],int(v)) if i==2 else t[i]+int(v)
print('%d of %d frames long, worst %d ms; pipelines %d (%d slow, %d ms), libraries %d (%d slow, %d ms), states %d (%d slow)'%tuple(t))
P
