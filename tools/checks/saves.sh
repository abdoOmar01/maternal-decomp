# save at a frame, load, and play on: must equal the uninterrupted run
mkdir -p build/checks
O=build/checks; E=build/cmake/maternal.exe
python tools/warp.py $O/tele.srm 5880 73C0 --set 7408=01020304 --set 7454=E703E703 --set 7494=E703E703 --set 74D4=E703E703 --set 7514=E703E703 --set 7470=FFFFFFFFFFFFFFFF --set 7458=FFFFFFFF --set 761D=FF > /dev/null
t() { n=$1; r=$2; at=$3; end=$4; srm=$5
  s=""; [ -n "$srm" ] && { cp $srm $O/sv_$n.srm; s="--sram $O/sv_$n.srm"; }
  $E --headless --smooth --replay tests/replays/$r.txt --frames $end $s --ramlog $O/sv_$n.a --save-at $at $O/sv_$n.st > $O/sv_$n.e1 2>&1
  $E --headless --smooth --replay tests/replays/$r.txt --frames $end --load $O/sv_$n.st --ramlog $O/sv_$n.b > $O/sv_$n.e2 2>&1
  f=$(head -1 $O/sv_$n.b | cut -d' ' -f1); awk -v f=$f '$1>=f{print $1,$2,$4}' $O/sv_$n.a > $O/sv_$n.a2; awk '{print $1,$2,$4}' $O/sv_$n.b > $O/sv_$n.b2
  cmp -s $O/sv_$n.a2 $O/sv_$n.b2 && echo "$n: asked at $at, saved before frame $f, $(wc -l < $O/sv_$n.b2) frames identical" || { echo "$n: DIFFERENT from $(diff $O/sv_$n.a2 $O/sv_$n.b2 | sed -n 2p)"; tail -1 $O/sv_$n.e1 $O/sv_$n.e2; }; }
t walk1 random_2 9000 12000 & t walk2 random_2 9007 12000 & t walk3 random_4 12003 14000 & t story story 6000 10000 &
t tele teleport 1290 2900 $O/tele.srm & wait
python tools/checks/battlesave.py
