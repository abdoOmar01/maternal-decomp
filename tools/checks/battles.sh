# parts of random battles, 14 at once: battles.sh SECONDS SEED
# repeat one: battles.sh again SEED     (the number behind "seed" in a mismatch)
mkdir -p build/checks
O=build/checks; i=0; E=${EXE:-build/cmake/maternal.exe}
SETS="--set 7408=01020304 --set 7443=E703E703 --set 7454=E703E703 --set 7494=E703E703 --set 74D4=E703E703 --set 7514=E703E703"
python tools/warp.py $O/ba.srm 5880 73C0 $SETS > /dev/null
one() { $E --headless --verify --replay tests/replays/teleport.txt --sram $O/ba_$3.srm --fuzz-battles 680 $1 $2 $EXTRA -v > $O/ba_$3.txt 2>&1; r=$?
  [ $r -gt 1 ] && echo "$3: rc $r $(grep -h fatal -A2 $O/ba_$3.txt | cut -c1-400) seed $(grep -o "^battle.*" $O/ba_$3.txt | tail -1)"; }
if [ "$1" = again ]; then cp $O/ba.srm $O/ba_again.srm; one 0 $2 again; grep -E "MISM|NOTE|events$" $O/ba_again.txt | cut -c1-${W:-1800}; exit; fi
rm -f $O/ba_[0-9]*
for i in 1 2 3 4 5 6 7 8 9 10 11 12 13 14; do cp $O/ba.srm $O/ba_$i.srm; one $1 $(($2*100+i)) $i & done; wait
cat $O/ba_[0-9]*.txt | grep "^verify" | awk '{c[$2]+=$3; s[$2]+=$5; f[$2]+=$7; w[$2]+=$9; t+=$3+$9; b+=$7} END {for (k in c) if (f[k] || k ~ /f_23|F202|FEF8|F4CE/) printf "%s compared %d timed %d skipped %d failed %d\n", k, c[k], w[k], s[k], f[k]; print t " compared, " b " failed"}' | sort
cat $O/ba_[0-9]*.txt | grep -h " events$" | awk '{n+=$1} END {print n " events"}'
echo "$(cat $O/ba_[0-9]*.txt | grep -c '^NOTE') with a few pictures 1/60 s earlier or later"
cat $O/ba_[0-9]*.txt | grep "MISMATCH" | awk '{if (n[$2]++<3) print}' | sed 's/^\(.\{'${W:-330}'\}\).*| changed/\1 | changed/'
