# list a script: script.py BANK DEF OFFSET
import sys; sys.path[:0]=['tools','tools/checks']
from rom import Rom
from message import text
r=Rom()
# operands: a = message, j = where to go on if not, b = byte, w = word, f = flag, p = 4 byte place
OPS="0| j|1wb|0|1b|1b|1b|0|1m|1j|1j|1j|1bj|1bj|0|0|1f|1f|1fj|1b|1b|1b|1bbj|1bb|1j|1b|1bj|1j|1j|1w|1wj|1|1j|1j|1bbbbj|1bj|1bj|1b|1bj|1bj|1j|1j|1j|1j|1j|1j|1j|1j|1j|1bj|1b|1bj|1j|1j|1j|1mjj|1j|1j|1bj|1b|1b|1p|0w|1b|1j|1|1bj|1bj|1b|1|1b|1b|1b|1b|1|1b|1b|1|1|1j|1j|1b|1bj|1b|1bj|1|1|1|1|1b|1b|1b|1b|1b|0|1|1j|1b|1j|1j|1|1j|1|1|1|1|1|1".split('|')
OPS[1]='0j'
def walk(bank,d,start):
    todo=[start]; seen={}
    while todo:
        p=todo.pop()
        while p not in seen and p<256:
            c=r.byte(bank,d+p); a=p; p+=1
            if c>=len(OPS): seen[a]='?? %02X'%c; break
            o=OPS[c]; s='%02X'%c
            for k in o[1:]:
                if k in 'bf': s+=' %s%02X'%(k if k=='f' else '',r.byte(bank,d+p)); p+=1
                elif k=='j': t=r.byte(bank,d+p); s+=' ->%02X'%t; todo.append(t); p+=1
                elif k in 'wm':
                    w=r.byte(bank,d+p)|r.byte(bank,d+p+1)<<8; s+=' %04X'%w; p+=2
                    if k=='m': s+=' '+text(w,60)
                elif k=='p': s+=' '+' '.join('%02X'%r.byte(bank,d+p+i) for i in range(4)); p+=4
            seen[a]=s
            if o[0]=='0': break
    return seen
if __name__=='__main__':
    b,d,o=int(sys.argv[1]),int(sys.argv[2],16),int(sys.argv[3],16)
    for a,s in sorted(walk(b,d,o).items()): print('%02X %s'%(a,s))
