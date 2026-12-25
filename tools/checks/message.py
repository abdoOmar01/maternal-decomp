# print messages: message.py 385 3E8 ...  or  message.py table (those that menus use)
import sys; sys.path.insert(0,'tools')
from rom import Rom
r=Rom(); chr_=r.chr
def text(n, limit=300):
    e=[r.byte(24,0x8000+3*n+i) for i in range(3)]; p=0x20000+((e[0]|e[1]<<8|e[2]<<16)&0x1FFFF); s=''; k=0
    while len(s)<limit:
        c=chr_[p+k]; k+=1
        if c>=0x40: s+=chr(c&0x7F) if 0xA0<=c<=0xFE else '<%02X>'%c; continue
        t=r.byte(30,0xC22C+c)
        if t<4:
            s+='|%d '%t
            if t==0: break
        elif t==5: s+='{%02X%02X}'%(chr_[p+k+1],chr_[p+k]); k+=2
        elif t==4: s+='<at>'; k+=2
        elif t==6: s+=chr(chr_[p+k]&0x7F)*chr_[p+k+1]; k+=2
        elif t==7: s+='{n %02X%02X}'%(chr_[p+k+1],chr_[p+k]); k+=4
        elif t==8: s+='<goto>'; k+=2
        else: s+='<%02X>'%t
    return s
if __name__=='__main__':
    if sys.argv[1]=='table':
        for x in range(0,0x7C+12,2):
            n=r.byte(19,0xAA87+x)|r.byte(19,0xAA88+x)<<8; print('%02X %03X %s'%(x,n,text(n)))
    else:
        for a in sys.argv[1:]: print(a,text(int(a,16)))
