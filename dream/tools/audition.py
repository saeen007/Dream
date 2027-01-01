import subprocess, wave, numpy as np, sys, re
LANES={'PAD':(1,'PADP'),'BASS':(2,'BASP'),'ARP':(3,'ARPP'),'LEAD':(4,'LEDP')}
def phrase(lane):
    if lane=='PAD': return [([4,7,11],2400),([0,4,7],2400)]
    if lane=='BASS': return [([k],190) for k in [4,4,16,4,4,11,4,7, 0,0,12,0,2,2,14,2]]
    if lane=='ARP': return [([k],150) for k in [4,7,11,16,11,7,4,7, 0,4,7,12,7,4,0,4]]
    return [([16],600),([19],300),([21],300),([23],900),([21],300),([19],600)]
SEG=6.0
def script(lane):
    li,_=LANES[lane]
    L=["wait 400","tap SEL","wait 300",f"turn SELECT {li-4}","wait 50","tap ENV","wait 200",f"wav {lane}.wav"]
    for i in range(16):
        t=0
        if i: L+=["turn PRESET 1","wait 100"]; t+=100
        for keys,d in phrase(lane):
            L+= [f"key {k} down" for k in keys]+[f"wait {d}"]+[f"key {k} up" for k in keys]+["wait 20"]; t+=d+20
        L.append(f"wait {int(SEG*1000)-t}")
    L.append("wavstop"); return "\n".join(L)+"\n"
def measure(lane):
    open(f'/tmp/a_{lane}.txt','w').write(script(lane))
    subprocess.run(['mkdir','-p','/tmp/aud'])
    subprocess.run(['/home/claude/dream/dream/build/host/dream_host',f'/tmp/a_{lane}.txt','/tmp/aud'],capture_output=True,cwd='/home/claude/dream/dream')
    w=wave.open(f'/tmp/aud/{lane}.wav'); sr=w.getframerate(); d=np.frombuffer(w.readframes(w.getnframes()),dtype='<i2').astype(float).reshape(-1,2).mean(axis=1)
    res=[]
    for i in range(16):
        seg=d[int(i*SEG*sr):int((i*SEG+SEG-0.5)*sr)]
        pk=20*np.log10(np.abs(seg).max()/32768+1e-9); rms=20*np.log10(np.sqrt((seg**2).mean())/32768+1e-9)
        F=np.abs(np.fft.rfft(seg)); f=np.fft.rfftfreq(len(seg),1/sr); cen=(F*f).sum()/(F.sum()+1e-9)
        res.append((pk,rms,cen, np.isnan(seg).any()))
    return res
if __name__=='__main__':
    exec(open('/home/claude/gen/presets.py').read())
    for lane in sys.argv[1:]:
        r=measure(lane); lst=LISTS[LANES[lane][1]]
        for (n,e,p),(pk,rms,cen,nan) in zip(lst,r): print(f"{lane:5s} {n:16s} {e} peak {pk:6.1f} rms {rms:6.1f} cen {cen:6.0f}{' NAN' if nan else ''}")
