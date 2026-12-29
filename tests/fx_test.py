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
 'src':['synth=1','chords=1'],'thru':['synth=1','wave=1'],'fold':['synth=1','wave=1','shape=1'],'saw':['synth=1','wave=2','chords=1'],'fm':['synth=1','wave=6','shape=.5'],'saw-midi':['synth=1','wave=2','play=220','play=330'],'voc':['voc=1','wave=2','chords=1'],'voc-midi':['voc=1','wave=2','play=110'],'grain':['tex=1'],'grain-low':['tex=1','gpitch=1'],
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
ok('vocoder: its note, or MIDI\'s',at(Y['voc'],c,60)>.03 and at(Y['voc-midi'],c,57)>.02 and at(Y['voc-midi'],c,60)<.004);ok('grains: as heard, and an octave down',at(Y['grain'],c,60)>.02 and at(Y['grain-low'],c,48)>.015)
L={k:[late(Y[k],0),late(Y[k],1)] for k in('own','re','up','harm','key','re-midi','src','thru','saw','voc','saw-midi','voc-midi')};print('     ms behind the sound:',', '.join('%s %.0f %.0f'%(k,*v) for k,v in L.items()),'| chord: resynthesis %.0f, saw %.0f'%(late(r,2),late(Y['saw'],2)))
ok('no layer more than 25 ms behind on a note, 10 on MIDI\'s, 3 with no note to find',all(max(v)<25 for v in L.values()) and all(max(L[k])<10 for k in('re-midi','saw-midi','voc-midi')) and max(L['thru'])<3 and max(L['own'])==0,str(L))
ok('quiet between the notes',all(np.sqrt((Y[k][int(1.03*SR):int(1.08*SR)]**2).mean())<.02 for k in('re','saw','voc')),str([np.sqrt((Y[k][int(1.03*SR):int(1.08*SR)]**2).mean()) for k in('re','saw','voc')]));ok('everything at once: finite, and not wild',np.isfinite(Y['all']).all() and abs(Y['all']).max()<8,str(abs(Y['all']).max()))
# what real instruments taught: a harmon-muted trumpet's first harmonic is far under its fourth; a reed's third over its first, and that is not another note; mains hum is not sound
def made(m,db,d=1.):k=np.arange(int(d*SR))/SR;f=440*2**((m-69)/12);return .1*sum(10**(q/20)*np.sin(2*np.pi*f*(i+1)*k+i*i) for i,q in enumerate(db))*np.minimum(1,k/.005)*np.minimum(1,(d-k)/.02)
mute=np.concatenate([gap,made(77,[-15,-24,-4,0,-26,-22,-22,-34,-29,-43]),gap]);z=fx(['synth=1','wave=2'],mute);ok('a muted trumpet is followed',at(z,.5,77)>.02,str(at(z,.5,77)))
high=np.concatenate([gap,made(84.1,[0,-9,-12,-20]),gap]);z=fx(['synth=1','wave=2'],high);ok('a high note is not taken an octave low',at(z,.5,84.1)>.02 and at(z,.5,72.1)<.002,str((at(z,.5,84.1),at(z,.5,72.1))))
def heard(y):y.astype('f4').tofile(D+'/h');return np.array([l.split()[:5] for l in subprocess.run(['build/hear',D+'/h','0'],capture_output=True,text=True).stdout.splitlines()],float)
e=heard(np.concatenate([gap,made(62,[0,-14,5,-12,-16,-8,-20,-22]),gap]))[30:100];ok('a strong third harmonic is not a second note',((e[:,:4]>0).sum(1)==1).mean()>.95,str(((e[:,:4]>0).sum(1)==1).mean()))
e=heard(.05*np.sin(2*np.pi*50*np.arange(SR)/SR));ok('hum is not a note',(e[20:,:4]>0).sum()==0)
subprocess.run(['cc','-O2','-o','build/notes','tests/notes.c','src/pn_fx.c','src/pn_split.c','src/pn_resyn.c','src/pn_synth.c','src/pn_grain.c','src/pn_scale.c','src/pn_track.c','src/pn_bank.c','src/pn_voc.c','-lm'],check=True)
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
on={k[1] for k in msgs(n,0x90) if k[2]};ok('chords on one channel',{60,64,67}<=on,str(on));cc={k[1] for k in msgs(n,0xb0)};ok('CC numbers as chosen, or off',20 in cc and 16 not in cc and 11 not in cc,str(cc));ok('a clean end',r1 in(0,-15) and r2 in(0,-15),str((r1,r2)))
print(bad and '%d FAILED'%bad or 'all passed');sys.exit(bad>0)
