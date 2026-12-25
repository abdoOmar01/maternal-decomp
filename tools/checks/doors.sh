# walk through all doors: doors.sh [all]   (without `all`: against the last walk of the original)
mkdir -p build/checks
O=build/checks
[ "$1" = all ] || [ ! -d build/flash_o ] && timeout 280 python tools/flash.py --jobs 14 --dir flash_o --extra=--original > $O/fo.txt 2>&1
timeout 280 python tools/flash.py --jobs 14 --dir flash_c > $O/fc.txt 2>&1
tail -8 $O/fc.txt
python - <<'P'
import os,glob
n=0; bad=[]
for p in glob.glob('build/flash_c/*.log'):
    q=p.replace('flash_c','flash_o'); n+=1
    if open(p).read()!=open(q).read(): bad.append(os.path.basename(p))
print(n,'doors compared,',len(bad),'different',bad[:8])
P
