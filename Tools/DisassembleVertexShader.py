import re,sys
OP={0:'nop',1:'mov',2:'add',3:'sub',4:'mad',5:'mul',6:'rcp',7:'rsq',8:'dp3',9:'dp4',10:'min',11:'max',12:'slt',13:'sge',14:'exp',15:'log',16:'lit',17:'dst',18:'lrp',19:'frc',20:'m4x4',21:'m3x4',22:'m3x3',23:'m3x2',31:'dcl'}
NSRC={1:1,2:2,3:2,4:3,5:2,6:1,7:1,8:2,9:2,10:2,11:2,12:2,13:2,14:1,15:1,16:1,17:2,18:3,19:1,20:2,21:2,22:2,23:2}
def rt(t,n):
    return {0:'r%d',1:'v%d',2:'c%d',3:'a%d'}.get(t,None) and {0:'r%d',1:'v%d',2:'c%d',3:'a%d'}[t]%n or {4:['oPos','oFog','oPts'][n] if n<3 else 'o?',5:'oD%d'%n,6:'oT%d'%n}[t]
def typ(w): return ((w>>28)&7)|((w>>8)&0x18)
def dst(w):
    m=''.join(c for i,c in enumerate('xyzw') if (w>>16)&(1<<i))
    return rt(typ(w),w&0x7FF)+('.'+m if m!='xyzw' else '')
def src(w):
    s=(w>>16)&0xFF; sw=''.join('xyzw'[(s>>(2*i))&3] for i in range(4))
    while len(sw)>1 and sw[-1]==sw[-2]: sw=sw[:-1]
    if sw=='xyzw': sw=''
    r=rt(typ(w),w&0x7FF)
    if (w>>13)&1: r=r.split('[')[0]+'[a0.x]' if False else 'c[a0.x+%d]'%(w&0x7FF)
    neg=(w>>24)&0xF
    return ('-' if neg==1 else '')+r+('.'+sw if sw else '')
def dis(code):
    out=[];i=1
    while i<len(code) and code[i]!=0xFFFF:
        t=code[i];op=t&0xFFFF
        if op==0xFFFE: i+=1+((t>>16)&0x7FFF); continue
        if op==31: out.append('dcl'); i+=3; continue
        if op in NSRC:
            n=NSRC[op]; ops=[dst(code[i+1])]+[src(code[i+2+k]) for k in range(n)]
            out.append('%-4s %s'%(OP[op],', '.join(ops))); i+=2+n
        else: out.append('op%d ?'%op); i+=1
    return out
def load(log):
    shaders={};cur=None
    for l in open(log,errors='replace'):
        m=re.match(r'\[shader\] vertex shader #(\d+) \((.*?)\): vs_1_1, (\d+) dwords',l)
        if m: cur=int(m.group(1)); shaders[cur]=[]; continue
        m=re.match(r'\[shader\]  ([0-9A-F]{4}):(.*)',l)
        if m and cur is not None: shaders[cur]+= [int(x,16) for x in m.group(2).split()]
    return shaders
if __name__=='__main__':
    for k,v in load(sys.argv[1]).items():
        if len(sys.argv)>2 and str(k) not in sys.argv[2:]: continue
        print('#%d (%d dwords)'%(k,len(v)))
        for n,l in enumerate(dis(v)): print('  %3d %s'%(n,l))
