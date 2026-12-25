# random conversations and menus at 14 places at once: story.sh SECONDS SEED
mkdir -p build/checks
O=build/checks; i=0; rm -f $O/st_*
for p in "5880 73C0" "0AC0 2940" "2740 7C80" "2F40 6480" "C140 A0C0" "D780 F980" "5240 3A80" "6E80 EFC0" "E940 5E80" "C340 9DC0" "3680 8E00" "B240 7040" "A440 F140" "CB40 2580"; do i=$((i+1))
 ( python tools/warp.py $O/st_$i.srm $p --set 7408=01020304 --set 7443=E703E703 --set 7454=E703E703 --set 7494=E703E703 --set 74D4=E703E703 --set 7514=E703E703 >/dev/null
   timeout $(($1+60)) ${EXE:-build/cmake/maternal.exe} --headless --verify --replay tests/replays/teleport.txt --sram $O/st_$i.srm --fuzz-events 680 $1 $(($2*100+i)) $EXTRA -v > $O/st_$i.txt 2>&1; r=$?; [ $r -gt 1 ] && echo "place $i rc $r $(grep fatal -A2 $O/st_$i.txt | cut -c1-400)" ) & done; wait
cat $O/st_*.txt | grep "^verify" | awk '{c[$2]+=$3; s[$2]+=$5; f[$2]+=$7; w[$2]+=$9; t+=$3+$9; b+=$7} END {for (k in c) printf "%s compared %d timed %d skipped %d failed %d\n", k, c[k], w[k], s[k], f[k]; print t " compared, " b " failed"}' | sort
cat $O/st_*.txt | grep -h " events$" | awk '{n+=$1} END {print n " events"}'
cat $O/st_*.txt | grep "MISMATCH" | awk '{if (n[$2]++<3) print}' | sed 's/ | changed.*//' | cut -c1-420
