"""Listening tests. The first four are played as a Casio DH-100 would send them: channel 1, velocity, breath as aftertouch."""
import sys,subprocess,numpy as np;import os;sys.path.insert(0,os.path.dirname(os.path.abspath(__file__)))
def horn(phr,chords=False):
    ev=[];t=.1;last=-1;rng=np.random.default_rng(2)
    for notes,d,peak in phr:
        if notes:
            for n in notes:ev.append((t,0x90,n,int(peak*.8)))
            for k in range(int(d/.012)):
                x=k*.012/d;b=int(np.clip(peak*(min(1,k*.012/.05)*(.72+.28*np.sin(np.pi*min(1,x*1.1)))*(1 if x<.8 else (1-x)/.2*.6+.4))+rng.normal(0,1),1,127))
                if b!=last:ev.append((t+k*.012,0xd0,b,-1));last=b
            for n in notes:ev.append((t+d-(0 if chords else .01),0x80,n,64))
        else:ev.append((t,0xd0,0,-1));last=0
        t+=d
    ev.append((t,0xd0,0,-1));ev.sort(key=lambda e:e[0]);return ev,t+1.8
mel=lambda o:[([n+o] if n else [],d,p) for n,d,p in[(62,.5,70),(65,.25,80),(67,.25,85),(69,1.1,110),(67,.25,80),(65,.25,70),(62,.8,90),(0,.2,0),(60,.3,60),(62,.3,75),(65,.3,85),(69,.3,95),(72,1.3,122),(69,.4,80),(67,1.3,60)]]
J=[('Clarinet from the horn',horn(mel(0)),dict(model=0,mono=1,bright=.45)),('Sax, growling',horn(mel(-5)),dict(model=1,mono=1,bright=.6,growl=.35,air=.35)),('Flute with air',horn(mel(12)),dict(model=2,mono=1,air=.6,bright=.4,space=.5)),
('Free reed chords, as from the DM48X',horn([([60,64,67],1,80),([57,60,64],1,95),([53,57,60,65],1.2,110),([55,59,62,67],1.2,70),([60,64,67,72],2,115)],1),dict(model=3,bright=.6,vib=.3))]
out=[];t=0
for name,(ev,d),k in J:
    open('/tmp/e.txt','w').write(''.join('%.4f %d %d %d\n'%e for e in ev));r=subprocess.run(['/tmp/pr','/tmp/e.txt','/tmp/o.f32',str(d)]+[f'{a}={b}' for a,b in k.items()],capture_output=True,text=True);o=np.fromfile('/tmp/o.f32','f4').reshape(-1,2)
    print('%d:%02d %s | %s | rms %.3f peak %.2f finite %s'%(t//60,t%60,name,r.stderr.strip(),np.sqrt((o**2).mean()),abs(o).max(),np.isfinite(o).all()));out.append(o*.12/np.sqrt((o**2).mean()));t+=len(o)/48000
import players as test
for name,src,k in[('A flute in, a clarinet out','flute',dict(model=0)),('A harmonica in, a free reed out, chords and bends','harmonica',dict(model=3))]:
    T,B,_=test.P[src];x=np.concatenate([T+B,np.zeros(48000)]);x.astype('f4').tofile('/tmp/i.f32');r=subprocess.run(['/tmp/pr','mic','/tmp/i.f32','/tmp/o.f32']+[f'{a}={b}' for a,b in k.items()],capture_output=True,text=True);o=np.fromfile('/tmp/o.f32','f4').reshape(-1,2)
    print('%d:%02d %s | %s | rms %.3f peak %.2f'%(t//60,t%60,name,r.stderr.strip(),np.sqrt((o**2).mean()),abs(o).max()));out.append(o*.12/np.sqrt((o**2).mean()));t+=len(o)/48000
y=np.concatenate(out);y*=.89/abs(y).max();y.astype('f4').tofile('/tmp/y.f32');subprocess.run(['ffmpeg','-y','-loglevel','error','-f','f32le','-ar','48000','-ac','2','-i','/tmp/y.f32','-b:a','224k','Pneuma wind test.mp3'],check=True)
