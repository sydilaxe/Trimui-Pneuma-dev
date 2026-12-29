"""Synthetic players: a harmonica, a flute and a voice, tone and breath apart, with the notes they play."""
import numpy as np, subprocess
from scipy.signal import butter, lfilter
SR=48000; rng=np.random.default_rng(3)
mt=lambda m:440*2**((m-69)/12)
def env(n,a=.03,r=.08):
    e=np.ones(n);A=int(a*SR);R=int(r*SR);e[:A]=np.linspace(0,1,A)**1.5;e[-R:]*=np.linspace(1,0,R);return e
def bp(x,lo,hi):
    b,a=butter(2,[lo/(SR/2),hi/(SR/2)],'band');return lfilter(b,a,x)
def harp(phr):
    T=[];B=[];tr=[]
    for notes,d,bend in phr:
        n=int(d*SR);t=np.arange(n)/SR;e=env(n);y=np.zeros(n)
        for m in notes:
            c=np.zeros(n)
            if bend: c=-bend*np.clip((t-.25*d)/(.2*d),0,1)*np.clip((d*.9-t)/(.2*d),0,1)
            f=mt(m+rng.normal(0,.03)+c);ph=2*np.pi*np.cumsum(f)/SR
            for h in range(1,24):
                if mt(m)*h>12000:break
                y+=np.sin(h*ph+h)*h**-.9*(1.3 if 3<=h<=7 else 1)*(.55 if h%2==0 else 1)
        T.append(y*e*(1+.12*np.sin(2*np.pi*5*t))/len(notes)**.7)
        B.append(bp(rng.normal(size=n),600,7000)*e*.10);tr.append((sorted(notes),d,bend))
    return np.concatenate(T)*.13,np.concatenate(B),tr
def shaku(phr):
    T=[];B=[];tr=[]
    for m,d,sl in phr:
        n=int(d*SR);t=np.arange(n)/SR;e=env(n,.12,.25)
        c=-sl*np.exp(-t/.09)+.25*np.clip(t-.5,0,1)*np.sin(2*np.pi*4.6*t)
        ph=2*np.pi*np.cumsum(mt(m+c))/SR
        y=sum(a*np.sin(h*ph) for h,a in enumerate([1,.42,.2,.07,.04,.02],1))
        T.append(y*e*.22);nz=rng.normal(size=n)
        B.append((bp(nz,mt(m)*.8,mt(m)*2.2)*.12+bp(nz,1500,9000)*.10)*(e*.8+1.6*np.exp(-t/.07)*env(n,.01)));tr.append(([m],d,0))
    return np.concatenate(T),np.concatenate(B),tr
def voice(phr):
    T=[];B=[];tr=[]
    V={'a':(750,1200,2600),'e':(480,1900,2600),'i':(300,2250,3000),'o':(480,850,2500),'u':(330,800,2300)}
    for m,d,v1,v2,sl in phr:
        n=int(d*SR);t=np.arange(n)/SR;e=env(n,.05,.1);c=-sl*np.exp(-t/.07)+.35*np.clip((t-.35)*3,0,1)*np.sin(2*np.pi*5.3*t)
        f=mt(m+c);ph=2*np.pi*np.cumsum(f)/SR;w=np.clip((t/d-.35)/.3,0,1);y=np.zeros(n)
        F=[a+(b-a)*w for a,b in zip(V[v1],V[v2])]
        G=lambda x:sum(g/np.sqrt(1+((x-Fk)/bw)**2) for Fk,g,bw in zip(F,(1,.6,.35),(70,90,130)))+.01
        for h in range(1,70):
            if mt(m)*h>8000:break
            y+=np.sin(h*ph)*h**-.9*G(h*f)
        T.append(y*e*.2);B.append(bp(rng.normal(size=n),1200,8000)*e*.012+bp(rng.normal(size=n),4000,9000)*.05*np.exp(-t/.03));tr.append(([m],d,0))
    return np.concatenate(T),np.concatenate(B),tr
P={'low voice':voice([(43,1.0,'a','o',.5),(47,.8,'o','i',.3),(50,1.0,'e','a',.3),(55,1.6,'a','u',.5)]),'voice':voice([(57,1.0,'a','e',.5),(60,.7,'e','i',.3),(64,1.2,'o','a',.6),(62,.6,'a','u',.2),(57,1.6,'u','a',.4)]),
   'harmonica':harp([([60,64,67],1.1,0),([67],.5,0),([70],1.2,1.5),([67],.4,0),([62,67,71],1.1,0),([72],.5,0),([76,79],1.0,0),([72],.5,0),([60,64,67,72],1.7,0)]),
   'flute':shaku([(62,2.2,1.5),(65,1.2,.4),(67,1.8,.6),(69,1.0,.3),(67,1.0,.3),(62,2.8,1.2)])}
