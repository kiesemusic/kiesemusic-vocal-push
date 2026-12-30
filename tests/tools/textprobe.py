# Mischt gesprochenen Text (Windows-Stimme) mit einer Begleitung: Intro, Strophe, Zwischenspiel, Refrain, Outro
import sys,wave,numpy as np
def lies(p):
    w=wave.open(p); x=np.frombuffer(w.readframes(w.getnframes()),np.int16).astype(np.float32)/32768; return x.reshape(-1,w.getnchannels()).mean(1),w.getframerate()
teile=[lies(p)[0] for p in sys.argv[2:]]; sr=lies(sys.argv[2])[1]
at=[22.0]; at.append(at[0]+len(teile[0])/sr+18.0); L=int((at[1]+len(teile[1])/sr+16)*sr); t=np.arange(L)/sr; y=np.zeros(L,np.float32); rng=np.random.default_rng(1)
for i,k in enumerate(np.arange(0,L/sr,2.0)):
    a=int(k*sr); n=min(L-a,2*sr); u=np.arange(n)/sr
    for m in [(57,60,64,45),(53,57,60,41),(48,52,55,36),(55,59,62,43)][i%4]:
        f=440*2**((m-69)/12); y[a:a+n]+=.05*sum(np.sin(2*np.pi*f*h*u)/h for h in range(1,7))*np.exp(-u*.7)
for i,k in enumerate(np.arange(0,L/sr-.3,.5)):
    a=int(k*sr); n=int(.25*sr); u=np.arange(n)/sr
    y[a:a+n]+=(.35*np.sin(2*np.pi*(50*u+4*(1-np.exp(-u*30))))*np.exp(-u*16) if i%2==0 else .16*rng.standard_normal(n)*np.exp(-u*22))
    h=int(.06*sr); y[a:a+h]+=.04*rng.standard_normal(h)*np.exp(-np.arange(h)/sr*70)
r=[]
for a,x in zip(at,teile):
    i=int(a*sr); y[i:i+len(x)]+=x*.55/max(1e-6,abs(x).max()); r.append(f'{a:.1f}-{a+len(x)/sr:.1f}')
y*=.9/abs(y).max(); o=wave.open(sys.argv[1],'wb'); o.setnchannels(2); o.setsampwidth(2); o.setframerate(sr); o.writeframes((np.stack([y,y],1)*32767).astype('<i2').tobytes()); print(','.join(r))
