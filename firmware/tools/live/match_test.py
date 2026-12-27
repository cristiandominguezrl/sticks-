# Feasibility test: can a stick tell which scored song is playing, and where in it, from 10 to 20 s
# of sound? Usage: match_test.py <folder of 16 kHz mono s16le .pcm files>. Reference fingerprint:
# 12 bands, 31 frames a second, 1 bit each (about 11 kB a song). Nothing of this is in the firmware.
import numpy as np, glob, os, sys
SR=16000; HOP=512; N=1024; NB=12
def fp(x):
    n=(len(x)-N)//HOP
    idx=np.arange(N)[None,:]+HOP*np.arange(n)[:,None]
    S=np.abs(np.fft.rfft(x[idx]*np.hanning(N),axis=1))**2
    f=np.fft.rfftfreq(N,1/SR)
    ed=np.geomspace(60,7500,NB+1); bands=list(zip(ed[:-1],ed[1:]))
    E=np.stack([S[:,(f>=a)&(f<b)].sum(1) for a,b in bands],1)
    L=np.log(E+1e-9*E.max()+1e-12)
    D=np.maximum(np.diff(L,axis=0),0)          # rises only
    D-=D.mean(0); D/=D.std(0)+1e-9
    return D.astype(np.float32)
def room(x,rng,gain=0.01,noise=0.0002,echo=0.4,hp=90,chatter=0.0):
    y=x*gain
    # speaker with no low end: one-pole high-pass
    a=np.exp(-2*np.pi*hp/SR); z=np.zeros_like(y); prev=0; 
    from numpy import cumsum
    X=np.fft.rfft(y); fr=np.fft.rfftfreq(len(y),1/SR); X*= (fr/hp)/np.sqrt(1+(fr/hp)**2); y=np.fft.irfft(X,len(y))
    for d,g in ((0.023,echo),(0.061,echo*0.6),(0.117,echo*0.35)):
        k=int(d*SR); y[k:]+=g*y[:-k]
    y=y+rng.normal(0,noise,len(y))
    if chatter>0:   # people talking: noise shaped to the voice band, moving in level
        v=rng.normal(0,1,len(y)); V=np.fft.rfft(v); V[(fr<200)|(fr>3500)]=0; v=np.fft.irfft(V,len(y))
        xp=np.arange(0,len(y),SR//4); env=np.abs(np.interp(np.arange(len(y)),xp,rng.normal(0,1,len(xp))))
        y=y+v*env*chatter*np.std(y)/ (np.std(v*env)+1e-12)
    return y
songs={}
for p in sorted(glob.glob(os.path.join(sys.argv[1], '*.pcm'))):
    x=np.fromfile(p,dtype='<i2').astype(np.float32)/32768
    songs[os.path.basename(p)[:-4]]=(x,np.where(fp(x)>0.3,1.0,-0.35).astype(np.float32))
names=list(songs)
def match(q):
    best=[]
    for nm in names:
        F=songs[nm][1]
        if len(F)<len(q): best.append((-1,0)); continue
        c=sum(np.correlate(F[:,b],q[:,b],'valid') for b in range(NB))/(NB*len(q))
        i=int(c.argmax()); best.append((float(c[i]),i))
    order=np.argsort([-b[0] for b in best])
    return order[0],best[order[0]][1],best[order[0]][0],best[order[1]][0]
def run(label,secs,cond,stretch=1.0,trials=6):
    rng=np.random.default_rng(1); ok=0; okpos=0; tot=0; margins=[]; offs=[]
    for si,nm in enumerate(names):
        x=songs[nm][0]
        for t in range(trials):
            L=int(secs*SR); s=int(rng.integers(SR*5,len(x)-L-SR*5))
            q=x[s:s+L].copy()
            if stretch!=1.0: q=np.interp(np.arange(0,len(q),stretch),np.arange(len(q)),q)
            if cond: q=room(q,rng,**cond)
            g,i,c1,c2=match(fp(q)); tot+=1
            if g==si:
                ok+=1; margins.append(c1/max(c2,1e-6))
                if abs(i*HOP-s)<=0.064*SR: okpos+=1
                else: offs.append((i*HOP-s)/SR)
    print(f"{label:46s} {secs:3d}s  right song {100*ok/tot:5.1f}%  and place within 64 ms {100*okpos/tot:5.1f}%  margin {np.median(margins) if margins else 0:.2f}  misplaced by (s): {np.round(offs[:6],2)}")
party=dict(gain=0.01,noise=0.0002,echo=0.4,hp=90)
loudroom=dict(gain=0.01,noise=0.0002,echo=0.4,hp=90,chatter=1.0)
for secs in (10,20):
    run("clean file",secs,None)
    run("room: echo, no bass, hiss",secs,party)
    run("room + people talking as loud as the music",secs,loudroom)
run("played 2% faster (DJ pitch)",20,party,stretch=1.02)
run("played 6% faster",20,party,stretch=1.06)
