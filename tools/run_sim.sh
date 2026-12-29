#!/bin/bash
# usage: tools/run_sim.sh [games=160] [fingerprint-file]
#   Runs the headless simulation on 8 parallel workers and prints a balance summary.
#   With a second argument it also writes the per-game lines (sorted) to that file, which is
#   how a purely cosmetic change is proven not to alter gameplay: the files must be identical.
N=${1:-160}; OUT=${2:-}
ROOT="$(cd "$(dirname "$0")/.." && pwd)"; TMP=$(mktemp -d)
g++ -std=c++17 -O2 -I"$ROOT/src" "$ROOT/tools/sim.cpp" "$ROOT/src/Game.cpp" "$ROOT/src/AI.cpp" -o "$TMP/sim" || exit 1
PER=$((N/8))
for i in 0 1 2 3 4 5 6 7; do "$TMP/sim" $((1 + i*PER)) $PER > "$TMP/out.$i" & done; wait
cat "$TMP"/out.* | grep "^R" | sort -k2 -n > "$TMP/all.txt"
[ -n "$OUT" ] && cp "$TMP/all.txt" "$OUT"
awk '{ n++; if ($3==0) f++; else if ($3==1) w++; else u++; t+=$4; if ($4>mx) mx=$4; times[n]=$4 }
  END { asort(times); printf "games %d | Fire %d (%.0f%%) | Water %d | unfinished %d | avg %.0fs | median %.0fs | longest %.0fs\n", n, f, 100*f/n, w, u, t/n, times[int((n+1)/2)], mx }' "$TMP/all.txt"
rm -rf "$TMP"
