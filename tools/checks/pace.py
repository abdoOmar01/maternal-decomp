import sys,statistics as st
for p in sys.argv[1:]:
    r=[l.split() for l in open(p)]; r=[(int(a),float(b),int(c)) for a,b,c in r][120:]
    d=[b[1]-a[1] for a,b in zip(r,r[1:])]; d2=sorted(d)
    print(p,'n',len(d),'mean %.3f sd %.3f min %.2f p1 %.2f p99 %.2f max %.2f'%(st.mean(d),st.pstdev(d),d2[0],d2[len(d)//100],d2[-len(d)//100],d2[-1]),
      'late(>20ms)',sum(x>20 for x in d),'early(<13)',sum(x<13.3 for x in d),'queue min/max',min(x[2] for x in r),max(x[2] for x in r))
