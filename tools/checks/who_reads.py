"""who_reads.py BANK:ADDR ZP,ZP..|REG  -> after which call the value is read, and by which chain of calls"""
import sys; sys.path.insert(0,'tools')
import recomp, live; from rom import Rom
an=recomp.Analyzer(Rom(),recomp.load_config()).run(); lv=live.Live(an,live.replaced(),True)
R=dict(A=1,X=2,Y=4,C=8,Z=16,N=32)
code={l:{c[0]:c for c in cs} for l,cs in lv.fun.items()}
callers={}; tailers={}
for l,cs in lv.fun.items():
    if l in lv.replaced: continue
    for c in cs:
        for t in c[4] or []: callers.setdefault(t,[]).append((l,c[0]))
        for t in c[5]: tailers.setdefault(t,[]).append(l)
def scan(l,starts,bit):
    """-> direct reads, [(site, callee that reads)], returns"""
    d=code[l]; seen=set(); todo=list(starts); ret=False; direct=[]; sub=[]
    while todo:
        a=todo.pop(0)
        if a in seen or a not in d: continue
        seen.add(a); _,use,kill,succ,calls,tails,r,wild=d[a]
        if use&bit: direct.append('%d:%04X'%(l[0],a)); continue
        for t in list(calls or [])+tails:
            if lv.uses[t]&bit: sub.append(('%d:%04X'%(l[0],a),t))
        if wild: direct.append('%d:%04X WILD'%(l[0],a))
        if kill&bit or (calls and all(lv.must[c]&bit for c in calls)): continue
        if r or (tails and not all(lv.must[t]&bit for t in tails)): ret=True
        todo+=succ
    return direct,sub,ret
def walk(l,starts,bit):
    direct,sub,ret=scan(l,starts,bit)
    if direct: return [direct[0]],ret
    seen=set(); q=[([s],t) for s,t in sub]
    while q:
        ch,t=q.pop(0)
        if t in seen or t in lv.replaced: continue
        seen.add(t); d2,s2,_=scan(t,[t[1]],bit)
        if d2: return ch+[d2[0]],ret
        q+=[(ch+[s],u) for s,u in s2]
    return [],ret
for spec in sys.argv[1:]:
    f,b=spec.split('/'); l=live.parse_loc(f); res={}
    for r in b.split(','):
        bit=R.get(r) or live.zp(int(r,16)); seen=set(); todo=[l]
        while todo:
            t=todo.pop()
            if t in seen: continue
            seen.add(t); todo+=tailers.get(t,[])
            for o,a in callers.get(t,[]):
                ch,ret=walk(o,code[o][a][3],bit)
                if ch: res.setdefault(' > '.join(ch),set()).add(r); 
                if ret: todo.append(o)
    print(spec)
    for k,v in sorted(res.items()): print('   ',','.join(sorted(v)),':',k)
