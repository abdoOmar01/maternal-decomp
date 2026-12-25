# full wide pictures, C against original: every frame, by checksum
mkdir -p build/checks
O=build/checks; E=build/cmake/maternal.exe
python tools/warp.py $O/tele.srm 5880 73C0 --set 7408=01020304 --set 7454=E703E703 --set 7494=E703E703 --set 74D4=E703E703 --set 7514=E703E703 --set 7470=FFFFFFFFFFFFFFFF --set 7458=FFFFFFFF --set 761D=FF > /dev/null
one() { for m in c o; do f=""; [ $m = o ] && f=--original; $E --headless --smooth --width 428 $f --log-shown --replay tests/replays/$2.txt --frames $3 --ramlog $O/wd_$1_$m $4 >/dev/null 2>&1 & done; wait
 python - $1 <<'P'
import sys
n=sys.argv[1]; a,b=[[l.split()[3] for l in open('build/checks/wd_%s_%s'%(n,m))] for m in 'co']
seen=set(b); d=[i+1 for i,(x,y) in enumerate(zip(a,b)) if x!=y]; new=[i+1 for i,x in enumerate(a) if x not in seen]
print('%s: %d wide pictures, %d at another time, %d never in the original %s'%(n,len(a),len(d)-len(new),len(new),new[:12]))
P
}
one story story 10680 & one r2 random_2 16000 & one r1 random_1 16000 & one r4 random_4 16000 & one r3 random_3 16000 & one tele teleport 2900 "--sram $O/tele.srm" & wait
rm -f $O/wd_*
