#!/usr/bin/env bash
# X1: the frame rate on the HARDWARE device with every effect of the zone on (The Sanctuary, the
# map with the most objects, at 22:00 with the NPC fishers). Not part of verify.sh (it needs a GPU
# and measures wall-clock time). Prints the "fx fps" lines of the run; fails below 60 fps.
set -euo pipefail
cd "$(dirname "$0")/.."
EXE=build/win64/bin/Release/FishingChamp.exe
OUT=out/x1_perf
rm -rf "$OUT"; mkdir -p "$OUT"
cmake --build --preset win64-release --target FishingChamp >/dev/null
"$EXE" --hidden --vsync 0 --fixed-dt 0.0166667 --seed 1 --bots --no-audio --profile-dir "$OUT/profile" \
  --scenario tests/scenarios/x1_perf.fcs --shot-dir "$OUT/shots" --rules build/win64/test_out/g3/rules_22h.json \
  > "$OUT/stdout.txt" 2>&1
grep "Render device" "$OUT/stdout.txt"
grep "^fx fps" "$OUT/stdout.txt" | sed 's/, effects.*//' | tee "$OUT/fps.txt"
python -I -c "
import re,sys
v=[float(m) for m in re.findall(r'slowest frame [0-9.]+ ms \(([0-9.]+) fps\)', open('$OUT/fps.txt').read())]
print('slowest frame of all windows: %.1f fps' % min(v)); sys.exit(0 if v and min(v) > 60 else 1)"
