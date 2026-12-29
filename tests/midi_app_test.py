"""The whole app with pretend MIDI ports: a one-channel wind controller in, MPE out to the others, none of it back to the player."""
import os,pty,tty,time,subprocess,sys,tempfile,select
exe=os.path.abspath(sys.argv[1]);d=tempfile.mkdtemp(prefix='pneuma-');os.mkdir(d+'/dev');m=[]
for n in('horn','synth'):
    a,b=pty.openpty();tty.setraw(a);tty.setraw(b);os.symlink(os.ttyname(b),f'{d}/dev/{n}');m+=[a,b]
H,S=m[0],m[2];open(d+'/pneuma.txt','w').write('What plays=0\nSend MIDI=1\n')
def rd(f,t):
    b=b'';e=time.time()+t
    while time.time()<e:
        if select.select([f],[],[],.03)[0]:b+=os.read(f,9999)
    return b
bad=0
def ok(w,k,x=''):
    global bad;print('ok  ' if k else 'FAIL',w,'' if k else x);bad+=not k
p=subprocess.Popen([exe],cwd=d,env=dict(os.environ,SDL_VIDEODRIVER='dummy',SDL_AUDIODRIVER='dummy',PN_WINDOWED='1',PN_MIDI=d+'/dev/*'),stdout=open(d+'/log','w'),stderr=subprocess.STDOUT)
b=rd(S,3);ok('the zone is announced',bytes.fromhex('b06500b06406b00608') in b,b.hex());rd(H,.2)
ts=[]
for i in range(100):
    n=50+i%20;t=time.perf_counter();os.write(H,bytes([0xd0,40+i%60,0x90,n,90]));g=b''
    while bytes([n,90]) not in g and time.perf_counter()-t<1:
        if select.select([S],[],[],.2)[0]:g+=os.read(S,999)
    ts.append((time.perf_counter()-t)*1e3);os.write(H,bytes([0x80,n,0]));rd(S,.012)
ts.sort();ok('100 notes through as MPE, median %.2f ms, worst %.2f ms here'%(ts[50],ts[-1]),ts[-1]<900)
ok('nothing went back to the horn',not (x:=rd(H,.2)),x.hex() if x else '')
os.write(H,bytes([0x90,60,90]));rd(S,.2);p.terminate()
try:p.wait(4)
except Exception:p.kill()
b=rd(S,.2);ok('quitting lets a held note go',any(b[i]&0xf0==0x80 and b[i+1]==60 for i in range(len(b)-1)),b.hex());ok('a clean end',p.returncode in(0,-15),str(p.returncode))
# the same port as a DM48X (the pretend ports have no names, so PN_DM48 says which): a channel for each hole, two semitones, CC 7 as breath
rd(H,.1);rd(S,.1);p=subprocess.Popen([exe],cwd=d,env=dict(os.environ,SDL_VIDEODRIVER='dummy',SDL_AUDIODRIVER='dummy',PN_WINDOWED='1',PN_MIDI=d+'/dev/*',PN_DM48='0'),stdout=open(d+'/log2','w'),stderr=subprocess.STDOUT)
rd(S,3);os.write(H,bytes([0xb1,7,100,0x91,60,90,0xb2,7,50,0x92,67,90]));b=rd(S,.3);ok('DM48X: CC 7 goes out as each hole\'s pressure',b'\xd1\x64' in b and b'\xd2\x32' in b and b'\xb0\x07' not in b,b.hex())
def bends(b):return {b[i]&15:(b[i+1]|b[i+2]<<7)-8192 for i in range(len(b)-2) if b[i]&0xf0==0xe0}
os.write(H,bytes([0xe2,127,127]));x=bends(rd(S,.3));ok('DM48X: a full bend is two semitones of 48, on that note only',list(x)==[2] and abs(x[2]-8192*2/48)<=1,str(x))
os.write(H,bytes([0xe2,0,64,0xe0,0,96]));x=bends(rd(S,.3));ok('DM48X: the ribbon on channel 1 bends both',set(x)=={1,2} and all(abs(v-8192/48)<=1 for v in x.values()),str(x))
p.terminate()
try:p.wait(4)
except Exception:p.kill()
# the scale tools: C# goes to C in C major, E is a just third, over MPE; a tuning from the file is found by its name and kept
os.makedirs(d+'/dev',exist_ok=True);rd(H,.1);rd(S,.1);open(d+'/tunings.txt','w').write('Mine: 0 0 0 0 48 0 0 0 0 0 0 0\n')
def app(tuning,keys=''):
    open(d+'/pneuma.txt','w').write('What plays=0\nSend MIDI=1\nOne note, slurred=0\nNotes in the key=1\nTuning=%s\n'%tuning)
    return subprocess.Popen([exe],cwd=d,env=dict(os.environ,SDL_VIDEODRIVER='dummy',SDL_AUDIODRIVER='dummy',PN_WINDOWED='1',PN_MIDI=d+'/dev/*',PN_KEYS=keys),stdout=open(d+'/log3','w'),stderr=subprocess.STDOUT)
def end(p):
    p.terminate()
    try:p.wait(4)
    except Exception:p.kill()
for name,c in(('just, 5-limit',-13.69),('Mine',48)):
    p=app(name,'rl');rd(S,2);os.write(H,bytes([0x90,61,90,0x90,64,90]));b=rd(S,.3);x=bends(b);on=[b[i+1] for i in range(len(b)-2) if b[i]&0xf0==0x90];ok(name+': C# to C, E tuned, over MPE',on==[60,64] and len(x)==2 and abs(sorted(x.values(),key=abs)[1]-8192*c/4800)<=1,(str(on)+str(x)));rd(S,2.2);end(p);t=open(d+'/pneuma.txt').read();ok(name+': kept','Tuning=%s\n'%name in t and 'Notes in the key=1\n' in t,t)
sys.exit(bad)
