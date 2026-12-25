# pictures of the menus in 16:9, side by side with the original: menus.py
import sys,subprocess,os; sys.path[:0]=['tools']
from sweep import BOOT
from concurrent.futures import ThreadPoolExecutor
from PIL import Image, ImageChops
os.makedirs('build/checks',exist_ok=True)
E=os.path.abspath('build/cmake/maternal.exe')
base=list(BOOT)+["100 ."]
def press(b,w=40): return ["4 "+b,"%d ."%w]
A=press('A',60)
S={'command':A,'right':A+press('R')+A,'right2':A+press('R')*2+A,
 'down':A+press('D')+A,'down2':A+press('D')*2+A,'rd':A+press('R')+press('D')+A,
 'rdA':A+press('R')+press('D')+A+A,'state':press('S',60),'map':press('s',90)}
sets=['7408=01020304','7443=E703E703','7454=E703E703','7470=FFFFFFFFFFFFFFFF','7460=0102030405404142','7490=20304050','7410=1027','741F=03']
def run(k):
    f='build/checks/m_'+k; seq=base+S[k]+["100 ."]
    open(f+'.txt','w').write('\n'.join(seq)+'\n')
    cmd=[sys.executable,'tools/warp.py',f+'.srm','5880','73C0']
    for s in sets: cmd+=['--set',s]
    subprocess.run(cmd,check=True,capture_output=True)
    n=sum(int(l.split()[0]) for l in seq)-60
    ims=[]
    for m in ([],['--original']):
        r=subprocess.run([E,'--headless','--smooth','--width','428',*m,'--replay',f+'.txt','--frames',str(n+2),'--sram',f+'.srm','--shot',str(n),f+'.bmp'],capture_output=True,text=True)
        if r.returncode: return k,r.stderr[-300:],None
        ims.append(Image.open(f+'.bmp').convert('RGB'))
    return k,ImageChops.difference(*ims).getbbox(),ims[0]
im=Image.new('RGB',(3*428,3*240))
with ThreadPoolExecutor(9) as p:
    for i,(k,d,x) in enumerate(p.map(run,S)):
        print(k,'same as the original' if d is None else d)
        if x: im.paste(x,(i%3*428,i//3*240))
im.save('build/checks/menus.png')
