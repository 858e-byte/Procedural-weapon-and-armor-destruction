"""Procedural Armor Destruction, VR edition - three-way merge of a later PAD into this folder: base_0371 (what it was made from), this folder, the new one.
  py tools\\merge_pad.py <folder of the new PAD: src, shaders, data>      then settle the conflicts (<<<<<<<) by hand. GPL-3.0-or-later"""
import os,subprocess,shutil,sys
F=sys.argv[1]; T=os.path.join('work','mrg'); os.makedirs(T,exist_ok=True)
rd=lambda p: open(p,'rb').read()
nl=lambda b: b.replace(b'\r\n',b'\n')
BIN=('.esp','.nif','.dds','.hkx','.seq')
for top in ('src','shaders','data'):
    for d,_,fs in os.walk(os.path.join(F,top)):
        for f in fs:
            new=os.path.join(d,f); rel=os.path.relpath(new,F); mine=rel; base=os.path.join('base_0371',rel)
            if not os.path.exists(mine):
                os.makedirs(os.path.dirname(mine),exist_ok=True); shutil.copyfile(new,mine); print('new',rel); continue
            n,b,m=rd(new),rd(base),rd(mine)
            if f.endswith(BIN):
                if n!=b: print('BINARY',rel,'mine changed' if m!=b else 'copied'); 
                if n!=b and m==b: shutil.copyfile(new,mine)
                continue
            if nl(n)==nl(b): continue
            if nl(m)==nl(b): shutil.copyfile(new,mine); print('taken',rel); continue
            ps=[os.path.join(T,x) for x in ('m','b','n')]
            for p,x in zip(ps,(m,b,n)): open(p,'wb').write(nl(x))
            r=subprocess.run(['git','merge-file','-p','--diff3',*ps],capture_output=True)
            out=r.stdout.replace(b'\n',b'\r\n') if b'\r\n' in m else r.stdout
            open(mine,'wb').write(out); print('merged',rel,'conflicts',r.returncode)
    for d,_,fs in os.walk(os.path.join('base_0371',top)):
        for f in fs:
            rel=os.path.relpath(os.path.join(d,f),'base_0371')
            if not os.path.exists(os.path.join(F,rel)): print('GONE',rel)
