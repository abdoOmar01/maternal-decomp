# all checks at once, at most 14 programs: all.sh [verify|full]
mkdir -p build/checks
O=build/checks; mkdir -p $O
t() { local s=$SECONDS n=$1; shift; "$@" > $O/r_$n.txt 2>&1; echo "$n rc $? $((SECONDS-s))s"; }
t verify timeout 280 python tools/regress.py --verify &
t live python tools/live.py &
t sweep timeout 280 python tools/sweep.py --verify --count 24 --seed ${2:-5} --frames 1400 --jobs 6 &
wait
if [ "$1" = full ]; then
  t play timeout 280 python tools/regress.py --play &
  t diff timeout 280 python tools/regress.py --diff & wait
fi
grep -hE "FAILED|compared|never|golden: MIS|play: MIS|fatal|DIVERG" $O/r_verify.txt $O/r_sweep.txt | cut -c1-260 | sort | uniq -c | head -20
grep -h "MISMATCH f_" $O/r_verify.txt $O/r_sweep.txt | sed 's/.*MISMATCH/MISMATCH/' | sort -u -k2,2 | cut -c1-330 | head -20
tail -8 $O/r_live.txt
if [ "$1" = full ]; then for f in play diff; do tail -n 6 $O/r_$f.txt | cut -c1-300; done; fi
