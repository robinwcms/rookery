"""Train the on-device model and export int8 weights. Tiny BiGRU over hashed character n-grams."""
import sys, time, random, struct, numpy as np, torch, torch.nn as nn, torch.nn.functional as F
from data import *; import heldout
B,D,H=4096,48,64
def fnv(b):
    h=2166136261
    for c in b: h=((h^c)*16777619)&0xffffffff
    return (h^(h>>15))&0xffffffff            # fold: low bits of raw FNV are weak
def feats(w,known):
    lw=w.lower().encode("ascii","replace"); s=b"<"+lw+b">"
    f=[fnv(b"w"+lw)]+[fnv(b"3"+s[i:i+3]) for i in range(len(s)-2)][:14]
    if any(48<=c<58 for c in lw): f.append(fnv(b"#d"))
    if all(48<=c<58 or c==46 for c in lw): f.append(fnv(b"#n"))
    if b"." in lw and len(lw)>2: f.append(fnv(b"#x"))
    if known: f+= [fnv(b"#k"),fnv(b"#K")]
    return [x%B for x in f]
class Net(nn.Module):
    def __init__(s):
        super().__init__(); s.emb=nn.EmbeddingBag(B,D,mode="mean"); s.g1=nn.GRU(D,H,batch_first=True,bidirectional=True)
        s.g2=nn.GRU(2*H,H,batch_first=True,bidirectional=True); s.tag=nn.Linear(2*H,len(TAGS)); s.int=nn.Linear(4*H,len(INTENTS)); s.dr=nn.Dropout(.25)
    def forward(s,ids,off,lens):
        L=int(lens.max()); n=len(lens); e=s.emb(ids,off); x=e.new_zeros(n,L,D); m=torch.arange(L)[None]<lens[:,None]; x[m]=e
        p=lambda g,x:nn.utils.rnn.pad_packed_sequence(g(nn.utils.rnn.pack_padded_sequence(x,lens,batch_first=True,enforce_sorted=False))[0],batch_first=True)[0]
        h=s.dr(p(s.g1,s.dr(x))); h=s.dr(p(s.g2,h)); mean=h.sum(1)/lens[:,None]; mx=h.masked_fill(~m[...,None],-9).max(1)[0]
        return s.int(torch.cat([mean,mx],1)), s.tag(h)
def batch(ex):
    ids=[];off=[];lens=[];ti=[];tt=[]
    L=max(len(e[0]) for e in ex)
    for t,g,i,k in ex:
        lens.append(len(t)); ti.append(INTENTS.index(i)); tt.append([TAGS.index(x) for x in g]+[-100]*(L-len(t)))
        for w,kk in zip(t,k): off.append(len(ids)); ids+=feats(w,kk)
    return torch.tensor(ids),torch.tensor(off),torch.tensor(lens),torch.tensor(ti),torch.tensor(tt)
def spans(text,toks,tags):
    r={}
    for j in range(1,len(TAGS)):
        ix=[i for i,t in enumerate(tags) if t==j]
        if ix: r[TAGS[j]]=text[toks[ix[0]][1]:toks[ix[-1]][2]]
    return r
def evaluate(net,verbose=True):
    net.eval(); ok=sl=ns=0
    with torch.no_grad():
        for text,it,want in heldout.H:
            tk=tokenize(text); kn=[int(w.lower() in heldout.FILES) for w,_,_ in tk]
            a,b,c,_,_=batch([([w for w,_,_ in tk],["O"]*len(tk),it,kn)]); i,t=net(a,b,c); p=F.softmax(i[0],0); g=INTENTS[int(p.argmax())]
            s=spans(text,tk,t[0].argmax(1).tolist()); good=g==it; ok+=good
            for k,v in want.items(): ns+=1; sl+=s.get(k)==v
            if verbose and (not good or any(s.get(k)!=v for k,v in want.items())): print(f"  miss {text!r}: {g} {p.max():.2f} {s} want {it} {want}")
    net.train(); return ok,len(heldout.H),sl,ns
def export(net,path):
    out=bytearray(b"RKBN"+struct.pack("<6I",B,D,H,len(TAGS),len(INTENTS),0))
    def q(w):
        w=w.detach().numpy(); s=float(np.abs(w).max())/127 or 1e-9; out.extend(struct.pack("<f",s)); out.extend(np.clip(np.round(w/s),-127,127).astype(np.int8).tobytes())
        while len(out)%4: out.append(0)
    def f(w): out.extend(w.detach().numpy().astype("<f4").tobytes())
    q(net.emb.weight)
    for g in(net.g1,net.g2):
        for sfx in("","_reverse"):
            q(getattr(g,"weight_ih_l0"+sfx)); q(getattr(g,"weight_hh_l0"+sfx)); f(getattr(g,"bias_ih_l0"+sfx)+getattr(g,"bias_hh_l0"+sfx)*0); f(getattr(g,"bias_hh_l0"+sfx))
    for l in(net.tag,net.int): q(l.weight); f(l.bias)
    open(path,"wb").write(out); return len(out)
if __name__=="__main__":
    random.seed(7);torch.manual_seed(7);torch.set_num_threads(3)
    steps=int(sys.argv[1]); net=Net(); print("params",sum(p.numel() for p in net.parameters()))
    opt=torch.optim.AdamW(net.parameters(),3e-3,weight_decay=.01); sch=torch.optim.lr_scheduler.OneCycleLR(opt,6e-3,steps); t=time.time()
    for st in range(steps):
        a,b,c,i,g=batch([example() for _ in range(128)]); x,y=net(a,b,c)
        l=F.cross_entropy(x,i,label_smoothing=.03)+F.cross_entropy(y.transpose(1,2),g,ignore_index=-100)
        opt.zero_grad();l.backward();nn.utils.clip_grad_norm_(net.parameters(),1);opt.step();sch.step()
        if st%250==0: print(st,round(l.item(),3),round(time.time()-t),evaluate(net,False),flush=True)
    print(evaluate(net)); torch.save(net.state_dict(),"build/brain.pt"); print("bytes",export(net,"build/brain.bin"))
