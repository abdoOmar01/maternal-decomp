# functions left in some banks, with size and callers:  leftover.py 19 25
import sys; sys.path.insert(0,'tools')
import recomp; from live import replaced; from rom import Rom
an=recomp.Analyzer(Rom(),recomp.load_config()).run(); d=set(replaced()); callers={}
for l,f in an.funcs.items():
    for c in f.calls:
        if c[1]: callers.setdefault(c[1],set()).add(l)
    for e in f.exits:
        if e[2] in an.funcs: callers.setdefault(e[2],set()).add((l[0],l[1],'j'))
for b in map(int,sys.argv[1:]):
    fs=[(l,f) for l,f in sorted(an.funcs.items()) if l[0]==b and l not in d]
    print('bank',b,len(fs),'functions',sum(len(f.body) for l,f in fs))
    for l,f in fs: print('%04X:%d'%(l[1],len(f.body)),'<',' '.join(sorted('%d:%04X%s'%(c[0],c[1],c[2] if len(c)>2 else '') for c in callers.get(l,())))[:110])
