# fuzz at 14 places at once: fuzz.sh ROUNDS SEED
mkdir -p build/checks
cmake --build build/cmake 2>&1 | grep -E "warning|error|undefined"
O=build/checks; i=0; rm -f $O/fz_*
for p in "5880 73C0" "0AC0 2940" "2740 7C80" "2F40 6480" "C140 A0C0" "D780 F980" "5240 3A80" "6E80 EFC0" "E940 5E80" "C340 9DC0" "3680 8E00" "B240 7040" "A440 F140" "CB40 2580"; do i=$((i+1))
 ( python tools/warp.py $O/fz_$i.srm $p --set 7408=01020304 --set 7443=E703E703 --set 7454=E703E703 --set 7494=E703E703 --set 74D4=E703E703 --set 7514=E703E703
   timeout 100 build/cmake/maternal.exe --headless --verify --replay tests/replays/teleport.txt --frames 740 --sram $O/fz_$i.srm --fuzz 680 $1 $(($2*100+i)) -v > $O/fz_$i.txt 2>&1; r=$?; [ $r -gt 1 ] && echo "place $i rc $r" ) & done; wait
cat $O/fz_*.txt | grep "^verify" | awk '{c[$2]+=$3; s[$2]+=$5; f[$2]+=$7; t+=$3; b+=$7} END {for (k in c) if (f[k]||s[k]>c[k]) printf "%s compared %d skipped %d failed %d\n", k, c[k], s[k], f[k]; print t " compared, " b " failed"}'
cat $O/fz_*.txt | grep "MISMATCH" | awk '{k=$2 $9 $10; if (n[$2]++<2) print}' | cut -c1-700
