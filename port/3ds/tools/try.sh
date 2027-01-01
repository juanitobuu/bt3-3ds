#!/bin/sh
# Runs bt3.3dsx in Citra for some seconds and prints its log.
#   try.sh <folder of a Citra copy with its own user/ folder> [selftest] [seconds]
set -e
citra=$1; mode=$2; secs=${3:-20}
root=$(cd "$(dirname "$0")/../../.." && pwd)
sd=$citra/user/sdmc/3ds/bt3
mkdir -p "$sd/disc/DATA"
rm -f "$sd/log.txt" "$sd/selftest.txt"
made=
trap 'rm -f "$sd/selftest.txt"; [ -z "$made" ] || rm -f "$made"' EXIT
if [ "$mode" = selftest ] && [ ! -e "$sd/disc/DATA/PZS3US1.AFS" ]; then
    made=$sd/disc/DATA/PZS3US1.AFS
    # an archive of two entries at 0x800 and 0x1000: "cero", "mundo"
    f=$made
    printf 'AFS\0\002\0\0\0\0\010\0\0\004\0\0\0\0\020\0\0\005\0\0\0' > "$f"
    printf 'cero' | dd of="$f" bs=1 seek=2048 conv=notrunc 2>/dev/null
    printf 'mundo' | dd of="$f" bs=1 seek=4096 conv=notrunc 2>/dev/null
fi
[ "$mode" = selftest ] && touch "$sd/selftest.txt"
cp "$root/port/build/3ds/bt3.3dsx" "$citra/"
# Until the run ends, the time is over or the program touches memory it does not have (a crash on the console).
(cd "$citra" && exec ./citra.exe bt3.3dsx > run.txt 2>&1) &
pid=$!
end=$(($(date +%s) + secs))
while [ "$(date +%s)" -lt $end ] && kill -0 $pid 2>/dev/null; do
    grep -qE 'end of the run|FATAL|failed$' "$sd/log.txt" 2>/dev/null && sleep 1 && break
    head -c 4000000 "$citra/run.txt" | grep -q 'unmapped' && break
    sleep 1
done
kill $pid 2>/dev/null || true
wait $pid 2>/dev/null || true
cat "$sd/log.txt"
grep -iE 'unmapped|undefined instr|exception|abort|Critical' "$citra/run.txt" | cut -c1-200 | head -10 || true
