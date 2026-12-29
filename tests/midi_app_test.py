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
b=rd(S,.2);ok('quitting lets a held note go',any(b[i]&0xf0==0x80 and b[i+1]==60 for i in range(len(b)-1)),b.hex());ok('a clean end',p.returncode in(0,-15),str(p.returncode));sys.exit(bad)
