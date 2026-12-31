"""The mic's area: what is heard in a sound, what the synthesis effect makes of it and how soon, and the whole app with a recording for a mic."""
import os,pty,select,subprocess,sys,tempfile,time,tty
from concurrent.futures import ThreadPoolExecutor
import numpy as np
sys.path.insert(0,os.path.dirname(os.path.abspath(__file__)))
import players
SR=48000;D=tempfile.mkdtemp(prefix='pneuma-');bad=0
def ok(w,k,x=''):
    global bad;print('ok  ' if k else 'FAIL',w,'' if k else x);bad+=not k
def tone(m,d,a=.005):
    k=np.arange(int(d*SR))/SR;f=440*2**((m-69)/12);e=np.minimum(1,k/a)*np.minimum(1,(d-k)/.02);return sum(np.sin(2*np.pi*f*h*k+h*h)*h**-.9*(1.3 if 3<=h<=7 else 1) for h in range(1,18) if f*h<11000)*e*.09
gap=np.zeros(9600);x=np.concatenate([gap,tone(60,.7),gap,tone(67,.7),gap,tone(60,.8)+tone(64,.8)+tone(67,.8),gap]);x+=np.random.default_rng(1).normal(0,.0008,len(x));ON=[.2,1.1,2.0]
def fx(a,x=x):
    n=D+'/'+'_'.join(a);x.astype('f4').tofile(n+'.i');r=subprocess.run(['build/fx',n+'.i',n+'.o',*a],capture_output=True,text=True);assert r.returncode==0,(a,r.stderr[-1500:]);return np.fromfile(n+'.o','f4').reshape(-1,2).mean(1)
def at(y,t,note):                                         # how much of a note there is in 0.35 s from t
    s=y[int(t*SR):int((t+.35)*SR)];w=np.hanning(len(s));return 4*abs((s*w*np.exp(-2j*np.pi*440*2**((note-69)/12)*np.arange(len(s))/SR)).sum())/len(s)
def late(y,i):                                            # ms behind the sound, to half its loudness
    a=int(ON[i]*SR)-960;e,r=(np.sqrt(np.convolve(q[a:a+24000]**2,np.ones(240)/240,'same')) for q in(y,x));return (np.argmax(e>.5*np.median(e[9600:20000]))-np.argmax(r>.5*np.median(r[9600:20000])))/48
J={'own':['own=1'],'re':['resyn=1','chords=1'],'up':['resyn=1','pitch=7'],'form':['resyn=1','formant=12'],'harm':['resyn=1','harm=1'],'sub':['resyn=1','sub=1'],'key':['resyn=1','pull=1','scale=1','key=4'],'re-midi':['resyn=1','play=440'],'phrase':['resyn=1','rec=.85','speed=.5'],
 'src':['synth=1','chords=1'],'thru':['synth=1','wave=1'],'fold':['synth=1','wave=1','shape=1'],'saw':['synth=1','wave=2','chords=1'],'fm':['synth=1','wave=6','shape=.5'],'saw-midi':['synth=1','wave=2','play=220','play=330'],'voc':['voc=1','wave=2','chords=1'],'voc-midi':['voc=1','wave=2','play=110'],'grain':['tex=1'],'grain-low':['tex=1','gpitch=1'],'sub2':['resyn=1','sub2=1'],'sub3':['resyn=1','sub3=1'],'g-up':['tex=1','semis=36'],'g-down':['tex=1','semis=-24'],'g-subs':['tex=1','gsub1=1','gsub2=1','gsub3=1'],'g-wash':['tex=1','gsize=.9','dense=1'],'g-buzz':['tex=1','gsize=0','dense=1'],
 'all':['own=1','resyn=1','synth=1','voc=1','tex=1','harm=1','sub=1','blur=.9','chords=1','gpitch=4','res=1','shape=1','wave=3']}
with ThreadPoolExecutor(3) as p:Y=dict(zip(J,p.map(fx,J.values())))
c,gg,ch=.5,1.35,2.35;pure=np.concatenate([gap,.15*np.sin(2*np.pi*261.63*np.arange(48000)/SR)]);PF=fx(['synth=1','wave=1','shape=.6'],pure);PU=fx(['own=1'],pure)
ok('the sound itself is untouched and not delayed',abs(Y['own'][4800:]-x[4800:len(Y['own'])]).max()<1e-4)
r=Y['re'];ok('resynthesis: the note, the next, and a chord',all(abs(at(r,t,n)/at(x,t,n)-1)<.25 for t,n in((c,60),(c,72),(gg,67),(ch,60),(ch,64),(ch,67))),str([at(r,t,n)/at(x,t,n) for t,n in((c,60),(c,72),(gg,67),(ch,60),(ch,64),(ch,67))]))
ok('a fifth up, and nothing left where it was',at(Y['up'],c,67)>.03 and at(Y['up'],c,60)<.003)
ok('formants an octave up: the same note, brighter',at(Y['form'],c,60)>.03 and at(Y['form'],c,72)/at(Y['form'],c,60)>1.3*at(r,c,72)/at(r,c,60))
lv=lambda q:np.sqrt((Y[q][int(c*SR):int((c+.35)*SR)]**2).mean());ok('moved, but no louder',all(.7<lv(q)/lv('re')<1.4 for q in('up','form','re-midi')),str([lv(q)/lv('re') for q in('up','form','re-midi')]))
h=60+12*np.log2(9);ok('harmonics added, none cancelled',all(at(Y['harm'],c,60+12*np.log2(k))>1.2*at(r,c,60+12*np.log2(k)) for k in range(2,17)));ok('an octave under',at(Y['sub'],c,48)>.03 and at(r,c,48)<.004)
ok('partials pulled into E major: C to B',at(Y['key'],c,59)>.03 and at(Y['key'],c,60)<.02);ok('its partials on a note from MIDI',at(Y['re-midi'],c,69)>.03 and at(Y['re-midi'],c,60)<.004)
ok('a recorded phrase goes on when the player has moved to another note',at(Y['phrase'],gg,60)>.03 and at(Y['phrase'],gg,67)<.01)
ok('synth, a waveform made from the sound: its note, its chord',at(Y['src'],c,60)>.03 and all(at(Y['src'],ch,n)>.02 for n in(60,64,67)));ok('synth, saw',at(Y['saw'],c,60)>.03 and at(Y['saw'],gg,67)>.03)
ok('folding makes harmonics that were not there',at(PF,c,60+12*np.log2(3))>.1*at(PF,c,60) and at(PU,c,60+12*np.log2(3))<.001);ok('FM by the sound',np.sqrt((Y['fm'][int(c*SR):int(c*SR)+9600]**2).mean())>.02)
ok('vocoder: its note, or MIDI\'s',at(Y['voc'],c,60)>.03 and at(Y['voc-midi'],c,57)>.02 and at(Y['voc-midi'],c,60)<.004)
ok('two and three octaves under',at(Y['sub2'],c,36)>.02 and at(Y['sub3'],c,24+12*np.log2(3))>.01,str((at(Y['sub2'],c,36),at(Y['sub3'],c,24+12*np.log2(3)))))
ok('grains three octaves up and two down, and all the octaves under',at(Y['g-up'],c,96)>.01 and at(Y['g-up'],c,60)<.004 and at(Y['g-down'],c,36)>.01 and all(at(Y['g-subs'],c,n)>.008 for n in(48,36,60)),str([at(Y['g-up'],c,96),at(Y['g-down'],c,36)]+[at(Y['g-subs'],c,n) for n in(48,36,60)]))
s6=.15*np.sin(2*np.pi*440*np.arange(SR*6)/SR)
def st(a,x):n=D+'/s_'+'_'.join(a);x.astype('f4').tofile(n+'.i');subprocess.run(['build/fx',n+'.i',n+'.o',*a],check=True,capture_output=True);return np.fromfile(n+'.o','f4').reshape(-1,2)
loud=lambda y,f:np.sqrt(np.mean([abs((q*np.hanning(4800)*np.exp(-2j*np.pi*f*np.arange(4800)/SR)).sum()*4/4800)**2 for q in y[SR*2:SR*2+4800*30].mean(1).reshape(30,4800)]));gh,gl=(st(['tex=1']+a,s6) for a in([],['gpitch=1']));ok('grains: as heard, and an octave down',loud(gh,440)>.03 and loud(gl,220)>.03 and loud(gl,440)<.004,str((loud(gh,440),loud(gl,220),loud(gl,440))))       # over three seconds: grains meet in and out of step
wsh,few,hard,soft,mid=(st(['tex=1']+a,s6) for a in(['gsize=.9','dense=1'],['dense=.1'],['gfade=0','dense=.3'],['gfade=1','dense=.3'],['wide=0']))
env=lambda y:np.sqrt(np.convolve((y[SR*4:]**2).mean(1),np.ones(480)/480,'valid'));ok('a wash never stops, and a few grains have gaps',env(wsh).min()>.02 and (env(few)<1e-4).mean()>.4,str((env(wsh).min(),(env(few)<1e-4).mean())))
jump=lambda y:abs(np.diff(y[SR:],axis=0)).max();ok('hard edges only with no crossfade',jump(hard)>3*jump(soft),str((jump(hard),jump(soft))));ok('stereo: in the middle, or all across',abs(mid[:,0]-mid[:,1]).max()<1e-6 and np.corrcoef(few.T)[0,1]<.95)
# A and B: what each does to the other. A tone an octave and a bit under for the synth, by MIDI
AB=lambda r,*a:st(['synth=.7','wave=6','shape=0','play=1000','tex=.7','a=2','b=4','route=%d'%r,'depth=1','tone=1','reach=0',*a],s6);ln=lambda y,f:(lambda s:abs((s*np.hanning(len(s))*np.exp(-2j*np.pi*f*np.arange(len(s))/SR)).sum())*4/len(s))(y[SR*4:].mean(1));mx,rg,am,fm,cr=(AB(r) for r in(0,1,2,4,6))
ok('A + B: both, and nothing between',ln(mx,440)>.02 and ln(mx,1000)>.01 and ln(mx,560)<.002 and ln(mx,1440)<.002,str([ln(mx,f) for f in(440,1000,560,1440)]))
oa,ob=(AB(0,'balance=%d'%q) for q in(-1,1));ok('the mix leans all the way to either',ln(oa,1000)>.01 and ln(oa,440)<.001 and ln(ob,440)>.02 and ln(ob,1000)<.001,str([ln(oa,1000),ln(oa,440),ln(ob,440),ln(ob,1000)]))
ok('A ring B: the sum and the difference, not the two',min(ln(rg,560),ln(rg,1440))>5*max(ln(rg,440),ln(rg,1000)),str([ln(rg,f) for f in(440,1000,560,1440)]))
ok('A AM B: B, with sidebands',ln(am,440)>.02 and ln(am,560)>.005 and ln(am,1440)>.005 and ln(am,1000)<.003,str([ln(am,f) for f in(440,1000,560,1440)]))
ok('A FM B: more than one pair of them',all(ln(fm,f)>.002 for f in(560,1440,1560,2440)),str([ln(fm,f) for f in(560,1440,1560,2440)]));ok('crossed: each bends the other, and nothing runs away',.02<np.sqrt((cr[SR*4:]**2).mean())<.4 and abs(cr).max()<1.2)
vw=np.concatenate([s6[:SR*3]*0,.15*np.sin(2*np.pi*3000*np.arange(SR*3)/SR)]);bright=lambda y:(lambda S,q:(S[q>2000]).sum()/S.sum())(abs(np.fft.rfft(y[SR*4:].mean(1)))**2,np.fft.rfftfreq(len(y)-SR*4,1/SR));vc,vm=(st(['tex=.7','reach=0','synth=.7','wave=2','play=110','cutoff=1','a=4','b=2','depth=1','route=%d'%r],vw) for r in(7,0))
ok('A vocodes B: a saw\'s own notes, where A has its spectrum',bright(vc)>.5 and np.sqrt((vc[SR*4:]**2).mean())>.01 and ln(vc,2970)>3*ln(vc,3000),str((bright(vc),np.sqrt((vc[SR*4:]**2).mean()),ln(vc,2970),ln(vc,3000))))
yv,yo=(st(['tex=.7','semis=-12','synth=.7','wave=2','play=110','cutoff=1','a=4','b=2','depth=1','route=%d'%r],vw) for r in(9,0));ok('you vocode A + B: the synth\'s notes where your spectrum is',bright(yv)>5*bright(yo) and np.sqrt((yv[SR*4:]**2).mean())>.01,str((bright(yv),bright(yo),np.sqrt((yv[SR*4:]**2).mean()))))
oc=lambda y,f:loud(y,f);o1,o3,sf=(st(['oct=1']+q,s6) for q in(['o1=1'],['o1=.5','o3=.5'],['shift=7','slev=1']));ok('octaves: one down, three down, and a fifth up, each by itself',oc(o1,220)>.08 and oc(o1,440)<.002 and oc(o3,55)>.03 and oc(sf,659.26)>.05 and oc(sf,440)<.004,str((oc(o1,220),oc(o1,440),oc(o3,55),oc(sf,659.26),oc(sf,440))))
ch3=.05*sum(np.sin(2*np.pi*f*np.arange(SR*6)/SR) for f in(261.63,329.63,392.));oy=st(['oct=1','o1=1'],ch3);ok('and of a chord, all three notes',min(oc(oy,f/2) for f in(261.63,329.63,392.))>.5*max(oc(oy,f/2) for f in(261.63,329.63,392.))>.015,str([oc(oy,f/2) for f in(261.63,329.63,392.)]))
on=np.concatenate([np.zeros(SR),s6]);oy=st(['oct=1','o1=1'],on);e=np.convolve(abs(oy.mean(1)),np.ones(480)/480,'full');ok('soon: within 15 ms of an A, the 5 this takes to measure among them',np.argmax(e>.5*e[SR*3:SR*4].mean())-SR<48*15,str((np.argmax(e>.5*e[SR*3:SR*4].mean())-SR)/48))
gr=st(['tex=.8','semis=-12','gsize=.7','dense=.9','resyn=.8','a=4','b=1','route=10'],s6);ok('grains into the resynthesis: rebuilt at the grains\' pitch, nothing at yours',loud(gr,220)>.03 and loud(gr,440)<.006 and abs(gr).max()<1,str((loud(gr,220),loud(gr,440),abs(gr).max())))
# the filter as an engine: a synth through it, at a note given; a saw at 110 has something everywhere
SW=['synth=.7','wave=2','cutoff=1','loud=0','bright=0','play=110','a=2'];VF=lambda *q:st(SW+['b=6','filt=1',*q],s6);op=st(SW,s6);lo,hi,rs,bp=(VF(*q) for q in(['kcut=.45'],['kcut=.45','kshape=4'],['kcut=.45','kres=.85'],['kcut=.45','kshape=2']));q4=lambda y,k:20*np.log10(ln(y,110*k)/ln(op,110*k))
ok('through the CEM low: whole below, 24 dB an octave above',abs(q4(lo,1))<3 and -29<q4(lo,24)-q4(lo,12)<-17,str([round(float(q4(lo,k)),1) for k in(1,2,6,12,24)]));ok('high, the other way round; band, in between',q4(hi,1)<-20 and q4(hi,24)>-4 and q4(bp,1)<q4(bp,6)>q4(bp,40),str([[round(float(q4(y,k)),1) for k in(1,6,24,40)] for y in(hi,bp)]))
ok('resonance sings where it stands, and nothing runs away',max(q4(rs,k) for k in range(4,9))>q4(lo,6)+8 and q4(rs,1)>-5 and abs(rs).max()<1,str(([round(float(q4(rs,k)),1) for k in range(1,10)],abs(rs).max())))
rf=st(['resyn=.8','a=1','b=6','filt=1','kcut=.38'],x[:SR*3]);ro=st(['resyn=.8','a=1','b=0'],x[:SR*3]);bz=lambda y:(lambda S,q:(S[q>800]).sum()/S.sum())(abs(np.fft.rfft(y.mean(1)))**2,np.fft.rfftfreq(len(y),1/SR));ok('resynthesis through the filter, and not beside it',bz(rf)<.1*bz(ro) and np.sqrt((rf**2).mean())>.2*np.sqrt((ro**2).mean()),str((bz(rf),bz(ro),np.sqrt((rf**2).mean()),np.sqrt((ro**2).mean()))))
rs2=st(['resyn=.8','synth=.8','cutoff=.3','loud=0','bright=0','a=1','b=2','route=10'],x[:SR*3]);ok('resynthesis through the synth\'s filter',bz(rs2)<.3*bz(ro) and np.sqrt((rs2**2).mean())>.004,str((bz(rs2),bz(ro),np.sqrt((rs2**2).mean()))))
# a harmonica, two notes exactly an octave apart: the synth (sines) plays both, if the player is one who can
_o=np.arange(SR)/SR;_e=np.minimum(1,np.minimum(_o,1-_o)/.01);_r=lambda f,g:sum(g*np.sin(2*np.pi*f*h*_o+h*h)*h**-.8 for h in range(1,12));PAIR=np.concatenate([np.zeros(9600),(_r(392,.05)+_r(784.3,.08))*_e,np.zeros(4800),_r(392,.09)*_e,np.zeros(4800)]);OQ=['synth=1','wave=6','shape=0','chords=1','cutoff=1','loud=0','bright=0','res=0','lo=120','hi=2400'];oy,on_=fx(OQ+['octaves=1'],PAIR),fx(OQ,PAIR)
ok('two an octave apart: both, for a harmonica only',at(oy,.6,79)>.3*at(oy,.6,67)>0 and at(on_,.6,79)<.1*at(on_,.6,67),str([at(y,.6,n) for y in(oy,on_) for n in(67,79)]));ok('and the lower alone is one',at(oy,1.7,79)<.1*at(oy,1.7,67),str([at(oy,1.7,n) for n in(67,79)]))
# the washes as engines: beside the sound, and what another engine makes going into one
WQ=np.concatenate([tone(69,.8),np.zeros(SR*5)]);wa=lambda q:st(['own=0']+q,WQ);w_s,w_gs,w_g,w_n=(wa(q) for q in(['wash0=.8','a=7'],['tex=.8','gsize=.4','dense=.6','semis=-12','a=4','b=7','wash0=.8','route=10'],['tex=.8','gsize=.4','dense=.6','semis=-12','a=4'],['a=0']));e_=lambda y,a,b:np.sqrt((y[int(a*SR):int(b*SR)]**2).mean())
ok('the sustainer goes on after the note',e_(w_s,2,3)>.02*e_(w_s,.4,.8)>1e-5 and e_(w_n,2,3)<1e-4,str((e_(w_s,2,3),e_(w_s,.4,.8),e_(w_n,2,3))));ok('grains into the sustainer: it is the grains that go on, an octave down',e_(w_gs,2.5,3.5)>5*e_(w_g,2.5,3.5)+1e-5 and loud(w_gs,220)>1e-3>20*loud(w_s,220),str((e_(w_gs,2.5,3.5),e_(w_g,2.5,3.5),loud(w_gs,220),loud(w_s,220))))
# a vowel, an s, a vowel: the s comes through resynthesis at once and the vocoder as noise, plays no note, and can be made softer
_n=SR//2;_t=np.arange(_n)/SR;_v=sum(np.sin(2*np.pi*130*h*_t+h*h)/h**1.2 for h in range(1,50))*np.minimum(1,np.minimum(_t,_t[::-1])/.005);_v*=.1/np.sqrt((_v**2).mean());_z=np.random.default_rng(4).normal(size=_n);_z=_z-np.convolve(_z,np.ones(9)/9,'same');_z*=.04/np.sqrt((_z**2).mean());VS=np.concatenate([_v,_z,_v]);sl=lambda y,a,b:np.sqrt((y[int(a*SR):int(b*SR)]**2).mean())
sr,sv,sn,sp,sf,sq=(st(a,VS) for a in(['resyn=.8','a=1'],['voc=.9','wave=2','a=3'],['voc=.9','wave=2','a=3','sing=0'],['synth=.7','wave=2','a=2','release=.05'],['filt=1','a=6','kcut=.9'],['filt=1','a=6','kcut=.9','soft=1']))
ok('an s goes through resynthesis, at once',sl(sr,.51,.55)>.015 and sl(sr,.6,.65)>.02,str((sl(sr,.51,.55),sl(sr,.6,.65))));ok('through the vocoder as noise',sl(sv,.6,.9)>3*sl(sn,.6,.9),str((sl(sv,.6,.9),sl(sn,.6,.9))));ok('it plays no note, and the vowel after it does',sl(sp,.75,.95)<.15*sl(sp,.2,.45) and sl(sp,1.1,1.4)>.7*sl(sp,.2,.45),str((sl(sp,.75,.95),sl(sp,.2,.45),sl(sp,1.1,1.4))));sy=st(['synth=.7','wave=2','a=2','release=.05','spit=.5'],VS);ok('S in the synth: there at once, and the notes as they were',sl(sy,.515,.55)>5e-3 and sl(sy,.75,.95)>5*sl(sp,.75,.95) and abs(sl(sy,.1,.45)/sl(sp,.1,.45)-1)<.02,str((sl(sy,.515,.55),sl(sy,.75,.95),sl(sp,.75,.95),sl(sy,.1,.45),sl(sp,.1,.45))));ok('S softer: the s, and not the vowel',sl(sq,.55,.95)<.3*sl(sf,.55,.95) and abs(sl(sq,.1,.45)/sl(sf,.1,.45)-1)<.05,str((sl(sq,.55,.95),sl(sf,.55,.95),sl(sq,.1,.45),sl(sf,.1,.45))))
inb=st(['synth=.7','wave=6','shape=0','play=1000','tex=1','a=2','b=4','route=10'],s6);ok('A into B: the grains are of the synth',ln(inb,1000)>.02 and ln(inb,440)<.002,str([ln(inb,f) for f in(1000,440)]))
L={k:[late(Y[k],0),late(Y[k],1)] for k in('own','re','up','harm','key','re-midi','src','thru','saw','voc','saw-midi','voc-midi')};print('     ms behind the sound:',', '.join('%s %.0f %.0f'%(k,*v) for k,v in L.items()),'| chord: resynthesis %.0f, saw %.0f'%(late(r,2),late(Y['saw'],2)))
ok('no layer more than 25 ms behind on a note, 10 on MIDI\'s, 3 with no note to find',all(max(v)<25 for v in L.values()) and all(max(L[k])<10 for k in('re-midi','saw-midi','voc-midi')) and max(L['thru'])<3 and max(L['own'])==0,str(L))
ok('quiet between the notes',all(np.sqrt((Y[k][int(1.03*SR):int(1.08*SR)]**2).mean())<.02 for k in('re','saw','voc')),str([np.sqrt((Y[k][int(1.03*SR):int(1.08*SR)]**2).mean()) for k in('re','saw','voc')]));ok('everything at once: finite, and not wild',np.isfinite(Y['all']).all() and abs(Y['all']).max()<8,str(abs(Y['all']).max()))
# west coast: each harmonic where the theory has it, filters that pass what they should, notes in the key
hm=lambda y,k:at(y,c,60+12*np.log2(k));W=['synth=1','wave=10','cutoff=.8','loud=0','bright=0','res=0']
Z=dict(zip(('sine','fm','fold','sym','own','low','high','env','third','sixth','two','arp','crazy'),ThreadPoolExecutor(3).map(fx,[W,W+['fm=.5','ratio=2'],W+['fold=.5'],W+['fold=.5','sym=.6'],W+['morph=1'],['synth=1','wave=2','cutoff=.35','loud=0','bright=0'],['synth=1','wave=2','cutoff=.6','filter=5','loud=0','bright=0'],W+['morph=.75','cutoff=.3','env=.8','decay=.3'],W+['harmony=1','scale=1'],W+['harmony=4','scale=1'],W+['wave2=10','step2=7','mix2=.5'],W+['harmony=3','scale=1','arp=8'],
 ['synth=1','wave=10','fold=1','fm=1','feedback=1','drive=1','dirt=2','res=1','ratio=9','env=1','gate=1','sym=1','morph=.6','harmony=3','arp=16','wave2=6','mix2=.5','step2=-24','filter=7','voices=6','release=1']])))
ok('a sine is a sine; FM at twice adds the odd ones; so does the folder, and symmetry the even ones',hm(Z['sine'],2)<.003 and hm(Z['fm'],3)>.02 and hm(Z['fm'],2)<.003 and hm(Z['fold'],3)>.05 and hm(Z['fold'],2)<.003 and hm(Z['sym'],2)>.03)
ok("morphed all the way, it is the sound's own wave",all(.4<(hm(Z['own'],k)/hm(Z['own'],1))/(hm(x,k)/hm(x,1))<2.5 for k in(2,3,4,5,7)),str([(hm(Z['own'],k)/hm(Z['own'],1))/(hm(x,k)/hm(x,1)) for k in(2,3,4,5,7)]))
ok('low pass, high pass',hm(Z['low'],8)<.1*hm(Z['low'],1) and hm(Z['high'],1)<.1*hm(Z['high'],12));e1,e2=(np.abs(np.fft.rfft(Z['env'][int(t*SR):int((t+.04)*SR)]))[40:].sum() for t in(.235,.8));ok('the filter opens at the start of a note and falls',e1>2*e2,str((e1,e2)))
# the filter's envelope and the follower, on one held note: how much is above 900 Hz at a time, and the follower's own value
nt=np.arange(int(1.2*SR))/SR;held=np.concatenate([np.zeros(SR//2),.2*np.sin(2*np.pi*220*nt)*np.minimum(1,np.minimum(nt,1.2-nt)/.004),np.zeros(SR)]);EB=['synth=1','wave=2','cutoff=.25','loud=0','bright=0','res=0','release=.6']
def top(y,t):s=np.abs(np.fft.rfft(y[int(t*SR):int(t*SR)+1920]*np.hanning(1920)));return s[36:].sum()/s.sum()
e=fx(EB+['env=.8','eatt=.7','decay=.3','esus=.4','erel=.3'],held);v=[top(e,t) for t in(.55,.69,1.2,1.6,1.9)];ok('the envelope: it opens over its attack, falls to its sustain, stays, and closes after the note',v[1]>4*v[0] and v[1]>4*v[2]>16*v[4] and abs(v[2]/v[3]-1)<.1,str(v))
two=np.concatenate([held[:SR],.2*np.sin(2*np.pi*330*np.arange(SR)/SR)]);v=[top(fx(EB+['env=.8','decay=.2','glide=.1','chords=0','legato=%d'%q],two),1.03) for q in(0,1)];ok('a slurred note starts the envelope again, but not with legato',v[0]>3*v[1],str(v))
own=[top(fx(['synth=1','wave=1','shape=.5','cutoff=.25','loud=0','bright=0','env=%g'%q,'decay=.5'],held),.53) for q in(0,.8)];ok('the sound itself starts it by getting loud',own[1]>3*own[0],str(own))
def fol(*a):
    held.astype('f4').tofile(D+'/f');q=np.array(subprocess.run(['build/fx',D+'/f',D+'/f.o','follow=1',*a],capture_output=True,text=True).stdout.split(),float);return q,q[int(1.2*SR/64)]
q,h=fol('up=.8','down=.7');on=(np.argmax(q>.95*h)-np.argmax(q>.05*h))*64/SR/(.9*h);off=q[int(1.7*SR/64):];of=(np.argmax(off<.05*h)-np.argmax(off<.95*h))*64/SR/(.9*h);ok('the follower keeps to its slew: %.0f ms up, %.0f down'%(on*1000,of*1000),abs(on/.437-1)<.08 and abs(of/.63-1)<.08)
q,h=fol('down=0');ok('and with none it is there in 5 ms',(np.argmax(q>.9*h)*64/SR-.5)<.009,str(np.argmax(q>.9*h)*64/SR-.5));ok('it opens the filter',top(fx(EB+['open=.8'],held),1.2)>5*top(fx(EB,held),1.2))
# struck notes, portamento, legato
def dips(f=440,db=8,n=3.):
    t=np.arange(int(n*SR))/SR;g=np.ones(len(t))
    for q in(1,1.5,2,2.5):g*=10**(-db/20*np.clip((.03-abs(t-q))/.018,0,1))
    return sum(np.sin(2*np.pi*f*h*t)/h for h in range(1,8))*.06*g*np.minimum(1,t/.01),t
def hits(y):y.astype('f4').tofile(D+'/hh');return [float(l) for l in subprocess.run(['build/fx',D+'/hh',D+'/hh.o','hits=1','synth=1','chords=0'],capture_output=True,text=True).stdout.split()]
h=[hits(dips(f)[0])[1:] for f in(110,440,880)];ok('the same note tongued again is a new one, within 30 ms',all(len(q)==4 and all(0<a-b-.012<.03 for a,b in zip(q,(1,1.5,2,2.5))) for q in h),str(h))
y0,t0=dips(db=0);h=[len(hits(y0*q)) for q in(10**(3*np.sin(2*np.pi*5*t0)/20),1+.6*np.sin(2*np.pi*30*t0),.02+t0/3)];ok('vibrato, a growl and a swell are not',max(h)<=2,str(h))
y,_=dips(220);z=fx(EB+['chords=0','env=.8','decay=.2'],y);ok('and it starts the envelope',top(z,1.03)>3*top(z,1.4),str((top(z,1.03),top(z,1.4))))
def slur(gapdb):t=np.arange(2*SR)/SR;f=np.where(t<1,261.63,392.);g=10**(-gapdb/20*np.clip((.03-abs(t-1))/.018,0,1));return sum(np.sin(2*np.pi*np.cumsum(f)*h/SR)/h for h in range(1,6))*.08*g*np.minimum(1,t/.01)
def pitch(y,t):s=y[int(t*SR):int(t*SR)+2400]*np.hanning(2400);S=np.abs(np.fft.rfft(s,1<<17));k=S[500:1500].argmax()+500;return 12*np.log2(k*SR/(1<<17)/261.63)
G=['synth=1','wave=10','cutoff=.9','loud=0','bright=0','release=.05','chords=0','glide=.65'];tongue=slur(12);smooth=slur(0);v=[pitch(fx(G,smooth),t) for t in(.8,1.03,1.12,1.6)];ok('portamento: %.1f, %.1f, %.1f, %.1f semitones'%tuple(v),abs(v[0])<.2 and .3<v[1]<v[2]<6.8 and abs(v[3]-7)<.2)
v=[pitch(fx(G+['onlyslur=1'],q),1.05) for q in(smooth,tongue)];ok('between slurred notes only: a tongued one is there at once',v[0]<5 and abs(v[1]-7)<.3,str(v))
v=[pitch(fx(['resyn=1','chords=0','glide=.65'],smooth),t) for t in(1.05,1.7)];ok('the resynthesis slides as well',.3<v[0]<6 and abs(v[1]-7)<.3,str(v))
# folding and driving a high note: nothing much between its harmonics
def dirt(a,f=3135.96):s=fx(['synth=1','wave=10','cutoff=1','loud=0','bright=0','res=0','play=%g'%f]+a,held)[int(.8*SR):int(1.3*SR)];S=np.abs(np.fft.rfft(s*np.blackman(len(s))))**2;q=np.fft.rfftfreq(len(s),1/SR);return 10*np.log10(S[(abs(q/f-np.rint(q/f))*f>12)&(q>50)].sum()/S.sum())
v=dirt(['fold=.8']),dirt(['drive=.7']);ok('folded and driven, a high note stays clean: %.0f and %.0f dB'%v,v[0]<-44 and v[1]<-55)
# a phrase of the sound, round and round, into every engine
once=np.concatenate([tone(69,.8),np.zeros(3*SR)])
for n,a in(('the sound itself',['own=1']),('resynthesis',['resyn=1']),('synth',['synth=1','wave=2']),('vocoder',['voc=1','wave=2']),('grains',['tex=1'])):z=fx(a+['tape=.8'],once);v=[at(z,t,69) for t in(1.9,2.7)];ok('a phrase plays on through %s'%n,min(v)>.015,str(v))
# steady tones as real rooms and breath make them, weak fundamentals and all: no note but the one that is played, whatever plays it
def steady(r):
    t=np.arange(int(1.2*SR))/SR;f=float(np.exp(r.uniform(np.log(110),np.log(1400))));ph=2*np.pi*f*np.cumsum(2**(r.choice([0,.3])*np.sin(2*np.pi*5*t)/12))/SR;a=np.array([-r.uniform(4,9)*np.log2(h) for h in range(1,20)])+r.normal(0,5,19);a[0]-=r.choice([0,8]);y=0
    if r.random()<.3:a[1::2]-=12
    for h,q in enumerate(a,1):
        if h*f<15000:y=y+10**(q/20)*(1+.25*np.sin(2*np.pi*r.uniform(.3,3)*t+r.uniform(0,6)))*np.sin(h*ph+r.uniform(0,6))
    y*=.12/np.sqrt((y**2).mean());y+=np.convolve(r.normal(0,1,len(t)),np.ones(4)/4,'same')*.12*10**(-r.uniform(18,34)/20);ir=r.normal(0,1,16800)*np.exp(-np.arange(16800)/4300);ir/=np.sqrt((ir**2).sum());m=len(y)+len(ir);y=y+.3*np.fft.irfft(np.fft.rfft(y,m)*np.fft.rfft(ir,m),m)[:len(y)];return y*np.minimum(1,t/.01)*np.minimum(1,(t[-1]-t)/.03),f
r=np.random.default_rng(3);ST=[steady(r) for _ in range(120)];LS=len(ST[0][0])+9600;XS=np.concatenate([np.concatenate([gap,y]) for y,_ in ST]);XS.astype('f4').tofile(D+'/st')
subprocess.run(['cc','-O2','-o','build/notes','tests/notes.c',*__import__('glob').glob('src/pn_[fsrgtbvoh]*.c'),'src/pn_wash.c','-lm'],check=True)
for n,a,most in(('one note at a time',['0','0','1'],1),('chords too',['0','0'],2)):
    A=np.array([l.split()[0] for l in subprocess.run(['build/notes',D+'/st',*a],capture_output=True,text=True).stdout.splitlines()],float);j=0
    for i,(_,f) in enumerate(ST):z=A[int((i*LS+9600+.12*SR)/64):int((i*LS+9600+1.1*SR)/64)];m=12*np.log2(np.maximum(z,1));j+=((abs(np.diff(m))>1)&(z[1:]>0)&(z[:-1]>0)).any()
    ok('%s: %d of 120 steady tones jump'%(n,j),j<=most)
ok('harmony in the key: a third over C is E, over G is B; a sixth under C is E',at(Z['third'],c,64)>.05 and at(Z['third'],gg,71)>.05 and at(Z['sixth'],c,52)>.05);ok('a second oscillator a fifth up',at(Z['two'],c,67)>.03 and at(Z['two'],c,60)>.03)
q=[max(at(Z['arp'][int((.45+i/8)*SR)-int(c*SR)*0:],0,n) if False else 4*abs((Z['arp'][int((.45+i/16)*SR):int((.45+i/16)*SR)+2400]*np.hanning(2400)*np.exp(-2j*np.pi*440*2**((n-69)/12)*np.arange(2400)/SR)).sum())/2400 for i in range(6)) for n in(60,64,67)];ok('one after another: all three come by',min(q)>.05,str(q));ok('all of it at its worst: finite, and not wild',np.isfinite(Z['crazy']).all() and abs(Z['crazy']).max()<4,str(abs(Z['crazy']).max()))
def told(y):y.astype('f4').tofile(D+'/t');return np.median(np.array([l.split() for l in subprocess.run(['build/fx',D+'/t',D+'/t.o','own=1','chords=1','tell=1'],capture_output=True,text=True).stdout.splitlines()],float)[25:55],0)
kk=np.arange(int(1.4*SR))/SR;har=lambda ks,f=261.6:.1*sum(np.sin(2*np.pi*f*k*kk+k)/k for k in ks)*np.minimum(1,kk/.01);hol,ope,gro,low=told(har(range(1,14,2))),told(har(range(1,14))),told(har(range(1,14))*(1+.6*np.sin(2*np.pi*35*kk))),told(har(range(1,14),110))
ok('hollow and open told apart, and a growl from a clean note, high or low',hol[0]>.85 and ope[0]<.7 and gro[1]>.4 and ope[1]<.12 and low[1]<.2,str((hol,ope,gro,low)))
def picked(n):
    import tempfile as tf;d=tf.mkdtemp();x[:int(1.6*SR)].astype('f4').tofile(d+'/i');subprocess.run([os.path.abspath(sys.argv[1]),'--file','i','o','2',str(n)],cwd=d,check=True,capture_output=True);y=np.fromfile(d+'/o','f4').reshape(-1,6)[:,:2];return np.isfinite(y).all(),np.sqrt((y[12000:]**2).mean())
P_=list(ThreadPoolExecutor(4).map(picked,range(1,17)));ok('all sixteen sounds sound, none of them wild',all(f and .012<l<.4 for f,l in P_),str([round(float(l),3) for f,l in P_]))
# what real instruments taught: a harmon-muted trumpet's first harmonic is far under its fourth; a reed's third over its first, and that is not another note; mains hum is not sound
def made(m,db,d=1.):k=np.arange(int(d*SR))/SR;f=440*2**((m-69)/12);return .1*sum(10**(q/20)*np.sin(2*np.pi*f*(i+1)*k+i*i) for i,q in enumerate(db))*np.minimum(1,k/.005)*np.minimum(1,(d-k)/.02)
mute=np.concatenate([gap,made(77,[-15,-24,-4,0,-26,-22,-22,-34,-29,-43]),gap]);z=fx(['synth=1','wave=2'],mute);ok('a muted trumpet is followed',at(z,.5,77)>.02,str(at(z,.5,77)))
high=np.concatenate([gap,made(84.1,[0,-9,-12,-20]),gap]);z=fx(['synth=1','wave=2'],high);ok('a high note is not taken an octave low',at(z,.5,84.1)>.02 and at(z,.5,72.1)<.002,str((at(z,.5,84.1),at(z,.5,72.1))))
def heard(y):y.astype('f4').tofile(D+'/h');return np.array([l.split()[:5] for l in subprocess.run(['build/hear',D+'/h','0'],capture_output=True,text=True).stdout.splitlines()],float)
e=heard(np.concatenate([gap,made(62,[0,-14,5,-12,-16,-8,-20,-22]),gap]))[30:100];ok('a strong third harmonic is not a second note',((e[:,:4]>0).sum(1)==1).mean()>.95,str(((e[:,:4]>0).sum(1)==1).mean()))
e=heard(.05*np.sin(2*np.pi*50*np.arange(SR)/SR));ok('hum is not a note',(e[20:,:4]>0).sum()==0)
subprocess.run(['cc','-O2','-o','build/notes','tests/notes.c','src/pn_fx.c','src/pn_split.c','src/pn_resyn.c','src/pn_synth.c','src/pn_grain.c','src/pn_oct.c','src/pn_wash.c','src/pn_filt.c','src/pn_hiss.c','src/pn_scale.c','src/pn_track.c','src/pn_bank.c','src/pn_voc.c','-lm'],check=True)
def quick(y):y.astype('f4').tofile(D+'/q');return np.array([l.split() for l in subprocess.run(['build/notes',D+'/q'],capture_output=True,text=True).stdout.splitlines()],float)      # what the synth is told, 750 times a second
def soon(ch):
    z=quick(np.concatenate([gap,sum(tone(n,.6) for n in ch),gap]))[150:550];hit=[all(any(abs(69+12*np.log2(q/440)-n)<.4 for q in row if q>0) for n in ch) for row in z]
    return next((i/.75 for i in range(len(hit)-30) if all(hit[i:i+30])),999)
T_={str(q):soon(q) for q in([60,64,67],[72,76,79],[79,83,86],[60,67],[72,74])};print('     ms to all of a chord\'s notes:',{k:round(v) for k,v in T_.items()});ok('chords, a bare fifth, and two notes a tone apart: all their notes within 60 ms',max(T_.values())<60,str(T_))
k=np.arange(SR)/SR;f=130.8*2**(np.clip(k-.2,0,.4)/.4*7/12);ph=2*np.pi*np.cumsum(f)/SR;z=quick(np.concatenate([gap,sum(np.sin(h*ph)*q for h,q in((1,.05),(2,.06),(3,.03),(4,.03),(5,.02),(6,.01)))*np.minimum(1,k/.01),gap]))[190:850]
def blips(z):m=np.where(z>0,69+12*np.log2(np.maximum(z,1)/440),0);st=np.r_[0,np.where((abs(np.diff(m,axis=0))>.9).any(1))[0]+1,len(z)];return sum(1 for a,b in zip(st[1:-2],st[2:-1]) if b-a<45)
f2=130.8*2**(-np.clip(k-.3,0,.06)/.06*9/12);ph2=2*np.pi*np.cumsum(f2)/SR;q2=quick(np.concatenate([gap,sum(np.sin(h*ph2)*q for h,q in((1,.05),(2,.06),(3,.03),(4,.03),(5,.02),(6,.01)))*np.minimum(1,k/.01),gap]))[190:850];ok('a quick fall of a sixth never becomes a chord',((q2>0).sum(1)<=1).mean()>.98,str(((q2>0).sum(1)<=1).mean()))
T3,B3,_=players.harp([([60,64,67],1.5,0),([59,62,67],1.5,0),([64,67,72],1.5,0)]);q3=quick(T3+B3);ok('held chords do not flicker',blips(q3)<=6,str(blips(q3)))
ok('a slide of a fifth is one note all the way',((z>0).sum(1)<=1).mean()>.98 and abs(12*np.log2(np.maximum(z[:,0],1)/f[np.minimum(((np.arange(190,850)/750-.2)*SR).astype(int),SR-1)]))[20:].max()<3,str((((z>0).sum(1)<=1).mean(),abs(12*np.log2(np.maximum(z[:,0],1)/f[np.minimum(((np.arange(190,850)/750-.2)*SR).astype(int),SR-1)]))[20:].max())))
# formants, on vowels that are known
V={'a':(750,1200),'e':(480,1900),'i':(300,2250),'o':(480,850),'u':(330,800)};er=[[],[]]
def vowels(b):
    phr=[(b,.8,'a','e',0),(b+2,.8,'i','o',0),(b+4,.8,'u','a',0)];T,B,_=players.voice(phr);f='%s/v%d'%(D,b);(T+B).astype('f4').tofile(f);A=np.array([l.split('|')[0].split() for l in subprocess.run(['build/hear',f,'0'],capture_output=True,text=True).stdout.splitlines()],float);o=[]
    for i,(m,d,a,e,_) in enumerate(phr):
        for v,p in((a,.27),(e,.84)):q=slice(int((i*d+(p-.07)*d+.04)*93.75),int((i*d+(p+.07)*d+.04)*93.75));o.append([12*np.log2(np.median(A[q,8+k])/V[v][k]) for k in(0,1)])
    return o
e=np.abs(np.array(sum((vowels(b) for b in(43,50)),[])));ok('vowels sung low: first formant within %.1f semitones, second %.1f (median)'%tuple(np.median(e,0)),(np.median(e,0)<1.5).all())
# notes in chords, and none that aren't there
r=np.random.default_rng(8);sh=[[0,4,7],[0,3,7],[0,5,9],[0,4],[0,7],[0,5],[0,3],[0,4,7,10],[0,4,9],[0,3,8]]
def notes(name,parts):
    f=D+'/'+name.replace(' ','');(parts[0]+parts[1]).astype('f4').tofile(f);A=np.array([l.split()[:4] for l in subprocess.run(['build/hear',f,'0'],capture_output=True,text=True).stdout.splitlines()],float);p=need=hit=extra=0
    for ns,d,_ in parts[2]:
        for q in A[int((p+.35*d+.04)*93.75):int((p+.85*d+.04)*93.75)]:m=[69+12*np.log2(z/440) for z in q if z>0];need+=len(ns);hit+=sum(any(abs(z-n)<.6 for z in m) for n in ns);extra+=sum(all(abs(z-n)>=.6 for n in ns) for z in m)
        p+=d
    ok('%s: %.0f%% of the notes heard, %.0f%% that are not there'%(name,100*hit/need,100*extra/need),hit/need>.97 and extra/need<.02)
notes('harmonica chords',players.harp([([int(b+k) for k in sh[r.integers(10)]],.5,0) for b in r.integers(50,76,40)]));notes('single notes',players.harp([([int(n)],.5,0) for n in r.integers(48,90,30)]));notes('voice',players.P['voice']);notes('flute',players.P['flute'])
# the app, a harmonica for a mic
exe=os.path.abspath(sys.argv[1]);T,B,_=players.harp([([60],1,0),([60,64,67],1.4,0)]);(T+B).astype('f4').tofile(D+'/in.f32')
def app(sets,sec,midi=b''):
    d=tempfile.mkdtemp(prefix='pneuma-');os.mkdir(d+'/dev');a,b=pty.openpty();tty.setraw(a);tty.setraw(b);os.symlink(os.ttyname(b),d+'/dev/synth');open(d+'/pneuma.txt','w').write(sets);p=subprocess.Popen([exe],cwd=d,env=dict(os.environ,SDL_VIDEODRIVER='dummy',SDL_AUDIODRIVER='dummy',PN_WINDOWED='1',PN_MIDI=d+'/dev/*',PN_SOUND=D+'/in.f32'),stdout=open(d+'/log','w'),stderr=subprocess.STDOUT);o=b'';t=time.time()+sec
    while time.time()<t:
        if select.select([a],[],[],.05)[0]:o+=os.read(a,9999)
        if midi and time.time()>t-sec/2:os.write(a,midi);midi=b''
    p.terminate()
    try:p.wait(4)
    except Exception:p.kill()
    return o,p.returncode
msgs=lambda b,s:[b[i:i+3] for i in range(len(b)-2) if b[i]==s and b[i+1]<128 and b[i+2]<128]
with ThreadPoolExecutor(2) as p:(m,r1),(n,r2)=p.map(lambda a:app(*a),[('What plays=2\nSend MIDI=1\n',5),('What plays=2\nSend MIDI=3\nCC: 1st formant, jaw=20\nCC: loudness=-1\nNotes from=1\n',5,bytes([0x90,57,90]))])
on={k[1] for c in range(0x91,0x95) for k in msgs(m,c) if k[2]};ok('the app sends what it hears as MPE: C, and the chord',{60,64,67}<=on,str(on))
ok('and its loudness, breath, brightness, throat and two formants as CCs',all(any(k[1]==c for k in msgs(m,0xb0)) for c in(11,2,74,71,16,17)))
last=[[k[2] for k in msgs(m,0xb0|c) if k[1]==74] for c in(1,2,3,4) if any(k[2] for k in msgs(m,0x90|c))];ok('each note of the chord with a brightness of its own',len(last)>2 and all(last) and len({x[-1] for x in last})>1,str([x[-3:] for x in last]))
on={k[1] for k in msgs(n,0x90) if k[2]};ok('chords on one channel',{60,64,67}<=on,str(on));cc={k[1] for k in msgs(n,0xb0)};ok('CC numbers as chosen, or off',20 in cc and 16 not in cc and 11 not in cc,str(cc));ok('a clean end',r1 in(0,-15) and r2 in(0,-15),str((r1,r2)))
print(bad and '%d FAILED'%bad or 'all passed');sys.exit(bad>0)
