# the situations behind crashes of story.sh
import sys,re,glob
sys.path[:0]=['tools','tools/checks']
from script import OPS
for f in sorted(glob.glob('build/checks/st_*.txt')):
    t=open(f,errors='replace').read()
    m=re.search(r'fatal: (.*)\n(.*)\n  changed: (.*)',t)
    if not m: continue
    d={}
    for a,v in re.findall(r'\b([0-9A-F]{4})=([0-9A-F]{2})\b',m[3]): d[int(a,16)]=int(v,16)
    g=lambda a:d.get(a,0)
    print(f[-9:],m[1],'|',m[2][-40:],'\n  touch %02X party %02X%02X%02X%02X area %02X def %02X%02X type %02X event %02X item %02X ptr %02X%02X'%(g(0x21),g(0x7408),g(0x7409),g(0x740A),g(0x740B),g(0x6801),g(0x6803),g(0x6802),g(0x6800),g(0x34),g(0x29),g(0x31),g(0x30)),end=' ')
    at=0x7E00+(g(0x6814)&15)
    while 0x7E00 in d and at in d:
        c=d[at]; n=sum({'w':2,'m':2,'p':4}.get(k,1) for k in OPS[c][1:]) if c<len(OPS) else 0
        print('| '+' '.join('%02X'%g(at+i) for i in range(1+n)),end=' '); at+=1+n
        if c==0: break
    print(m[3][-20:])
