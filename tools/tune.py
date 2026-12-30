"""Measures how far each model sits from the note asked for, and writes it down for pn_wind.c to take away. Also the check: tune.py --check"""
import ctypes,numpy as np,subprocess,sys,os
root=os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
C=np.ctypeslib
def build():
    open('/tmp/pwt.c','w').write('#include "pn_wind.h"\n#include <stdlib.h>\nvoid *mk(void){PwSynth*s=malloc(sizeof*s);pw_init(s);return s;}\nvoid run(void*s,int model,float bright,float air,int note,int breath,float*L,float*R,int n,int poly){PwParams p;pw_defaults(&p);p.model=model;p.bright=bright;p.air=air;p.vibrato=0;p.space=0;pw_init(s);unsigned char a[2]={0xd0,breath},m[3]={0x90,note,100};pw_midi(s,&p,a,2);pw_midi(s,&p,m,3);pw_process(s,&p,L,R,n);}\n')
    so=f'/tmp/pw{os.getpid()}_{build.n}.so';build.n+=1;subprocess.run(['gcc','-O2','-shared','-fPIC','-I',root+'/src','-o',so,'/tmp/pwt.c',root+'/src/pn_wind.c',root+'/src/pn_elec.c',root+'/src/pn_synth.c',root+'/src/pn_split.c',root+'/src/pn_dm48.c',root+'/src/pn_mpe.c','-lm'],check=True);return ctypes.CDLL(so)
build.n=0
def pitch(x,f):      # the strongest repeat near the note, by autocorrelation
    x=x-x.mean();X=np.fft.rfft(x,2*len(x));r=np.fft.irfft(abs(X)**2);lo,hi=int(48000/f/1.18),int(48000/f*1.18)+2;k=lo+r[lo:hi].argmax();a,b,c=r[k-1:k+2];return 48000/(k+.5*(a-c)/(a-2*b+c)),r[k]/r[0]
def go(L,m,n,b,br=.5,air=.0):
    l=np.zeros(48000,'f4');r=l.copy();s=L.mk;s.restype=ctypes.c_void_p;L.run(ctypes.c_void_p(s()),m,ctypes.c_float(br),ctypes.c_float(air),n,b,l.ctypes.data_as(ctypes.c_void_p),r.ctypes.data_as(ctypes.c_void_p),48000,0)
    x=l[24000:];f=440*2**((n-69)/12);p,q=pitch(x.astype(float),f);return 1200*np.log2(p/f),q,np.sqrt((x**2).mean()),x
if __name__=='__main__':
    names=['reed','sax','flute','free']
    if '--check' not in sys.argv:
        cal=np.zeros((4,16))
        for it in range(5):
            open(root+'/src/pn_wind_cal.inc','w').write(',\n'.join('{'+','.join('%.1ff'%v for v in r)+'}' for r in cal)+'\n');L=build()
            for m in range(4):
                for i in range(16):
                    e,q,a,_=go(L,m,36+4*i,80)
                    if q>.6 and a>.005 and abs(e)<150:cal[m][i]+=e
    L=build()
    for m in range(4):
        R=[(n,b,br)+go(L,m,n,b,br)[:3] for n in range(48,85,3) for b in(35,70,110,127) for br in(.2,.5,.8)]
        ok=[r for r in R if r[4]>.6 and r[5]>.004];e=np.abs([r[3] for r in ok]);print(names[m],'speaks %d of %d; off by median %.1f, 90%% under %.1f, worst %.1f cents'%(len(ok),len(R),np.median(e),np.percentile(e,90),e.max()),'| silent or wild:',[r[:3] for r in R if r not in ok][:6],'| level at 48/60/72/84:',[round(float(go(L,m,n,90)[2]),3) for n in(48,60,72,84)])
