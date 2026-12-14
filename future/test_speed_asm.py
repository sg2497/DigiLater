import re, random, struct
from keystone import *
from unicorn import *
from unicorn.arm_const import *
src=open('/mnt/project-files/emulator-tick/EmulatorCore.s').read()
a=src.index('EvalLayers  PROC'); b=src.index('RW_Done     BX      LR')+len('RW_Done     BX      LR')
eq=dict(re.findall(r'^(\w+)\s+EQU\s+(\d+)',src,re.M))
lines=[]
for l in src[a:b].split('\n'):
    l=l.split(';')[0].rstrip()
    if not l.strip(): continue
    if 'PROC' in l: lines.append(l.split()[0]+':'); continue
    if 'ENDP' in l: continue
    if re.match(r'^\w+$',l): lines.append(l+':'); continue
    m=re.match(r'^(\w+)\s+(.*)$',l)
    if m and not l[0].isspace(): lines.append(m.group(1)+':'); l=' '+m.group(2)
    for k,v in sorted(eq.items(),key=lambda kv:-len(kv[0])): l=re.sub(r'\b'+k+r'\b',v,l)
    lines.append(l)
enc,_=Ks(KS_ARCH_ARM,KS_MODE_THUMB).asm('\n'.join(lines),0x1000); code=bytes(enc)
M=0xffffffff
# A route in the reference: (srcLaneGlobalBit, ...) -> we describe routes semantically:
# (dstMask, srcWordAbs?) Use semantic form: list of (mask_dst, delta (src-dst within word), srcIndexRelToOut words)
def rot_r(x,r): r&=31; return ((x>>r)|(x<<(32-r)))&M if r else x
def route(hist,out,g):
    o=0
    for mask,rot,offw in g:
        o|=rot_r(hist[out+offw],rot)&mask
    return o
def addf(A,B,am):
    s=0;lane=0
    while lane<32:
        if am>>lane&1:
            lo=lane
            while lane<32 and am>>lane&1: lane+=1
            n=lane-1-lo; a=(A>>lo)&((1<<n)-1); b=(B>>lo)&((1<<n)-1); s|=((a+b)&((1<<(n+1))-1))<<lo
        else: lane+=1
    return s
def ref(sl,W,vec):
    hist=list(vec)
    for k,L in enumerate(sl):
        out=W+k
        prev=hist[out-W]
        if L['ifm'] and ((prev&L['ifm'])!=0)==bool(L['ifi']): hist.append(prev); continue
        A=route(hist,out,L['ra']); B=route(hist,out,L['rb'])
        A=(A&~L['tma'])|(L['tva']&L['tma']); B=(B&~L['tmb'])|(L['tvb']&L['tmb'])
        m=L['ops']; r=((A&B)&m[0])|((A|B)&m[1])|((A^B)&m[2])|((~(A|B))&m[3])|((~(A&B))&m[4])|addf(A&M,B&M,m[5])
        if m[6]:
            t,ar,am=L['rom']; adr=route(hist,out,ar)&am; r|=t[adr]&m[6]
        hist.append(r&M)
    return hist[-W:] if sl else hist[:W], hist
icount=[0]
def run(sl,W,vec):
    mu=Uc(UC_ARCH_ARM,UC_MODE_THUMB); mu.mem_map(0,0x100000); mu.mem_write(0x1000,code)
    DATA=0x20000;RT=0x30000;HIST=0x40000;ROMS=0x50000; blob=b'';rblob=b'';romblob=b''
    def put(g):
        nonlocal rblob
        addr=RT+len(rblob)
        for mask,rot,offw in g: rblob+=struct.pack('<IHh',mask,rot&31,offw*4)
        return addr
    for L in sl:
        pa=put(L['ra']);pb=put(L['rb']); rp=0
        if L['ops'][6]:
            t,ar,am=L['rom']; tp=ROMS+len(romblob); romblob+=struct.pack('<%dI'%len(t),*t)
            ap=put(ar); rp=ROMS+len(romblob); romblob+=struct.pack('<4I',tp,ap,len(ar),am)
        blob+=struct.pack('<7I',*L['ops'])+struct.pack('<IIII',pa,len(L['ra']),pb,len(L['rb']))+struct.pack('<7I',L['tma'],L['tva'],L['tmb'],L['tvb'],L['ifm'],L['ifi'],rp)
    assert len(blob)==72*len(sl)
    mu.mem_write(DATA,blob or b'\0'); mu.mem_write(RT,rblob or b'\0'); mu.mem_write(ROMS,romblob or b'\0')
    n=len(sl)
    mu.mem_write(HIST,struct.pack('<%dI'%(W+n+1),*(list(vec)+[0xDEADBEEF]*(n+1))))
    sp=0x80000; mu.reg_write(UC_ARM_REG_SP,sp)
    for r,v in zip([UC_ARM_REG_R0,UC_ARM_REG_R1,UC_ARM_REG_R2,UC_ARM_REG_R3],[DATA,n//W,W,HIST]): mu.reg_write(r,v)
    saved=[(UC_ARM_REG_R4,0x44),(UC_ARM_REG_R5,0x55),(UC_ARM_REG_R6,0x66),(UC_ARM_REG_R7,0x77),(UC_ARM_REG_R8,0x88),(UC_ARM_REG_R9,0x99),(UC_ARM_REG_R10,0xAA),(UC_ARM_REG_R11,0xBB)]
    for r,v in saved: mu.reg_write(r,v)
    mu.reg_write(UC_ARM_REG_LR,0x9001); mu.mem_write(0x9000,b'\x00\xbf'*8)
    c=[0]; mu.hook_add(UC_HOOK_CODE,lambda *x: c.__setitem__(0,c[0]+1))
    mu.emu_start(0x1001,0x9000,count=3000000); icount[0]=c[0]
    for r,v in saved: assert mu.reg_read(r)==v,'callee-saved clobbered'
    assert mu.reg_read(UC_ARM_REG_SP)==sp,'stack'
    p=mu.reg_read(UC_ARM_REG_R0); assert p==HIST+4*n,(hex(p))
    allh=list(struct.unpack('<%dI'%(W+n),mu.mem_read(HIST,4*(W+n))))
    assert mu.mem_read(HIST+4*(W+n),4)==b'\xef\xbe\xad\xde','overwrote past end'
    return list(struct.unpack('<%dI'%W,mu.mem_read(p,4*W))), allh
def L(ops,ra,rb,tma=0,tva=0,tmb=0,tvb=0,ifm=0,ifi=0,rom=None): return dict(ops=ops+[0]*(7-len(ops)),ra=ra,rb=rb,tma=tma,tva=tva,tmb=tmb,tvb=tvb,ifm=ifm,ifi=ifi,rom=rom)
def W1(src,dst,ago=1,W=1,dstw=0,srcw=0): return (1<<dst, (src-dst)&31, srcw-dstw-ago*W)
# old full adder via new format (W=1)
FA=[L([6,0,1],[W1(0,0),W1(0,1),W1(2,2)],[W1(1,0),W1(1,1),W1(2,2)]),
    L([6,0,1],[W1(0,0),W1(1,1),W1(0,2)],[W1(2,0),W1(1,1),W1(2,2)]),
    L([1,2],[W1(0,0),W1(1,1)],[W1(0,0),W1(2,1)])]
print('FA (old shape):',[run(FA,1,[w])[0][0] for w in range(8)],'instr',icount[0])
random.seed(11); n=0
for k in range(2000):
    W=random.randint(1,8); nl=random.randint(0,5); sl=[]
    for s in range(nl*W):
        layer=s//W; j=s%W
        def rg():
            g=[]
            for _ in range(random.randint(0,5)):
                ago=random.randint(1,layer+1); sw=random.randrange(W)
                g.append((random.getrandbits(32),random.randint(0,31),sw-j-ago*W))
            return g
        ops=[random.getrandbits(32) if random.random()<.6 else 0 for _ in range(7)]
        rom=None
        if ops[6]:
            bits=random.randint(0,5); rom=([random.getrandbits(32) for _ in range(1<<bits)],rg(),(1<<bits)-1)
        sl.append(L(ops,rg(),rg(),*[random.getrandbits(32) for _ in range(4)],ifm=(1<<random.randint(0,31)) if random.random()<.3 else 0,ifi=random.randint(0,1),rom=rom))
    for _ in range(2):
        v=[random.getrandbits(32) for _ in range(W)]
        o,allh=run(sl,W,v); r,rh=ref(sl,W,v)
        assert o==r and allh==rh,(k,W,nl); n+=1
print('random tests (history routes, ROM, ADD, ifmask, 1-8 words) passed:',n)
