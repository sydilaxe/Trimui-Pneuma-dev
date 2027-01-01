"""The app's own threads fed a synthetic flute, as fast as a real interface would: delay, pedal feeds, nothing late.  python3 tests/app_test.py BINARY"""
import os, subprocess, sys, tempfile
import numpy as np

exe = os.path.abspath(sys.argv[1])
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import players as test
work = tempfile.mkdtemp(prefix='pneuma-'); os.chdir(work)
T, B, _ = test.P['flute']
x = (T + B).astype('f4'); x.tofile('in.f32')
for mode in (1, 2):
    r = subprocess.run([exe, '--file', 'in.f32', 'out.f32', str(mode)], capture_output=True, text=True)
    o = np.fromfile('out.f32', 'f4').reshape(-1, 6); d = o[:, 5]; n = 1 << 17
    c = np.fft.irfft(np.fft.rfft(d[:n], 2 * n) * np.conj(np.fft.rfft(x[:n], 2 * n))); lag = int(c[:9000].argmax())
    m = min(len(d) - lag, len(x) - 4096); e = abs(d[lag:lag + m] - x[:m]).max()
    print('mode', mode, r.stderr.strip(), '| delay %.1f ms | dry feed differs by %.1e | rms: mix %.3f breath %.3f tone %.3f replaced %.3f dry %.3f'
          % (lag / 48, e, *[np.sqrt((o[:, i] ** 2).mean()) for i in (0, 2, 3, 4, 5)]))
env = dict(os.environ, SDL_VIDEODRIVER='dummy', SDL_AUDIODRIVER='dummy', PN_WINDOWED='1', PN_KEYS='!aRarrRdddddddddddddd!')
p = subprocess.Popen([exe], env=env, stdout=open('log', 'w'), stderr=subprocess.STDOUT)
try: p.wait(8)
except subprocess.TimeoutExpired: p.terminate(); p.wait(5)
print('app exit', p.returncode, '| settings kept:', os.path.exists('pneuma.txt'))
print([l for l in open('log', errors='replace').read().splitlines() if 'rror' in l or 'ail' in l][:4])
# MENU: a tap leaves, held it opens the audio settings (and the buttons are theirs). Settings from 0.6 are found under their new names
def run(keys, wait=9):
    open('pneuma.txt', 'w').write('What plays=2\nEngine=4\nFilter at each note=0.5\nFilter at each note moved by=1 0.3\nand its fall=0.6\n')
    for i in range(4):
        if os.path.exists('shot%d.ppm' % i): os.remove('shot%d.ppm' % i)
    p = subprocess.Popen([exe], env=dict(env, PN_KEYS=keys, SDL_RENDER_DRIVER='software'), stdout=open('log', 'w'), stderr=subprocess.STDOUT)
    try: return p.wait(wait)
    except subprocess.TimeoutExpired: p.terminate(); p.wait(5); return None
fails = 0
def ok(w, k, x=''):
    global fails; print('ok  ' if k else 'FAIL', w, '' if k else x); fails += not k
middle = lambda i: np.frombuffer(open('shot%d.ppm' % i, 'rb').read()[-640 * 480 * 3:], 'u1').reshape(480, 640, 3)[130:340, 45:595]
ok('a tap on MENU leaves', run('...mn...') == 0)
ok('held, it stays, and a tap leaves after that too', run('..!..m........n..!..aaab..!..mn', 12) == 0 and os.path.exists('shot2.ppm')); a, b, c = middle(0), middle(1), middle(2)
ok('and the audio settings are open, then closed by B', (a != b).mean() > .2 and (a != c).mean() < .02, str(((a != b).mean(), (a != c).mean())))
run('..arrrrx..mn'); s = open('pneuma.txt').read(); ok('0.6\'s filter settings are kept', all(q in s for q in ('Envelope opens filter=0.5\n', 'Envelope opens filter moved by=1 0.3\n', 'Envelope decay=0.6\n', 'Original sound=0.52')), s[-600:])
x.tofile('mic.f32'); env['PN_SOUND'] = 'mic.f32'; words = lambda i: np.frombuffer(open('shot%d.ppm' % i, 'rb').read()[-640 * 480 * 3:], 'u1').reshape(480, 640, 3)[10:34, 436:590]
ok('F1 records, plays and goes back to live, with a synth for an engine', run('..!1....!2....!1..!..mn') == 0); w = [(words(i) > 90).any() for i in range(4)]; ok('and says so', w == [False, True, True, False], str(w))
got = []
for keys in ('..arrrryx..mn', '..arrrra.s.x..mn', '..arrrra.s.s.x..mn'): run(keys); got.append([l for l in open('pneuma.txt') if l.startswith('Original sound=')][0].strip()[-4:])
ok('Y by itself does nothing; SELECT goes back a step: details, page, icons', got == ['0.52', '0.52', '=0.5'], str(got))
got = []
for keys in ('..arrrruxxrld.x..mn', '..arrrr.S....e..rla.x..mn', '..aul.dr.x..mn'): run(keys); z = dict(l.rstrip('\n').split('=', 1) for l in open('pneuma.txt')); got.append((z['Original sound'], z['Mic trim'], os.path.isdir('presets')))
ok('up goes to the pages\' names: X does nothing there, a page and back, and down is the slider it was on', got[0][0] == '0.52', str(got)); ok('SELECT held for half a second is still a tap: back to the icons', got[1][0] == '0.52' and not got[1][2], str(got)); ok('left of the first name is the last page', got[2][0] == '0.5' and float(got[2][1]) > 0, str(got))
run('..arrrr.S......!.....!..e..mn', 12); same = (middle(0) != middle(1)).mean(); ok('held on, the presets', same > .2, str(same))
import glob, shutil, wave
def wav(p): w = wave.open(p); b = np.frombuffer(w.readframes(w.getnframes()), 'u1').reshape(-1, 3).astype('i4'); return ((b[:, 0] << 8 | b[:, 1] << 16 | b[:, 2] << 24) >> 8) / 8388607, (w.getframerate(), w.getnchannels(), w.getsampwidth())
def inside(y):                     # it is a piece of what the mic heard, sample for sample
    q = np.concatenate([x, x]); c = np.fft.irfft(np.fft.rfft(q, 1 << 20) * np.conj(np.fft.rfft(y, 1 << 20))); at = int(c[:len(q) - len(y)].argmax()); return abs(q[at:at + len(y)] - y).max()
shutil.rmtree('phrases', True); r = run('..1........1....1..1......1.........mn', 14); f = sorted(glob.glob('phrases/*')); ok('each phrase is kept, with its settings', r == 0 and [os.path.basename(p) for p in f] == ['phrase 001.txt', 'phrase 001.wav', 'phrase 002.txt', 'phrase 002.wav'], str((r, f)))
y, how = wav('phrases/phrase 001.wav'); ok('as it came in, 48 kHz and 24 bits', how == (48000, 1, 3) and len(y) > 20000 and inside(y) < 1e-5, str((how, len(y), inside(y)))); ok('the settings are the ones it was played with', 'Envelope opens filter=0.5\n' in open('phrases/phrase 001.txt').read())
# one from elsewhere: stereo, 44.1 kHz, 16 bits. SETUP is one page back; its first line chooses the phrase
w = wave.open('phrases/a tune.wav', 'wb'); w.setparams((2, 2, 44100, 0, 'NONE', '')); w.writeframes((np.repeat(np.sin(2 * np.pi * 440 * np.arange(44100) / 44100), 2) * 9000).astype('<i2').tobytes()); w.close(); open('phrases/not one.wav', 'w').write('hello')
r = run('..drrra..dr..!x......!1..!1......!x.....!..mn', 14); w = [(words(i) > 90).any() for i in range(5)]; ok('a saved one plays round; X stops it, and plays it again; what isn\'t a sound is refused', r == 0 and w == [False, True, False, True, False], str((r, w)))
r = run('..1..........1....auuu.l.l.l.l..d.bbbb.rxxx..........!..mn', 14); z = dict(l.rstrip('\n').split('=', 1) for l in open('pneuma.txt')); lg = [l for l in open('log', errors='replace') if ' FLEX ' in l]
ok('FLEX: a phrase made ready once something is asked of it, and its settings kept', r == 0 and len(lg) == 1 and 'ready' in lg[0] and abs(float(z['Phrase: time']) - .8) < .01 and z['Phrase: pitch'] == '3', str((r, lg, z.get('Phrase: time'), z.get('Phrase: pitch'))))
# presets. Held SELECT opens the list; the first line saves (keyboard: down to SAVE), the second puts back what was
shutil.rmtree('presets', True)
def go(keys, wait=14, **first):
    if first: open('pneuma.txt', 'w').write(''.join('%s=%s\n' % (k.replace('_', ' '), v) for k, v in first.items()))
    for i in range(6):
        if os.path.exists('shot%d.ppm' % i): os.remove('shot%d.ppm' % i)
    q = subprocess.Popen([exe], env=dict(env, PN_KEYS=keys, SDL_RENDER_DRIVER='software'), stdout=open('log', 'w'), stderr=subprocess.STDOUT)
    try: r = q.wait(wait)
    except subprocess.TimeoutExpired: q.kill(); r = None
    return r, dict(l.rstrip('\n').split('=', 1) for l in open('pneuma.txt'))
OPEN = '..S...........e.'
r, now = go(OPEN + '!ada!b.mn', What_plays=0, Instrument=15, DOOM='0.6 0.7 0.8 0.9 0.5', Dirt=0, Growl=0.44, Key=3, Send_MIDI=1); p = 'presets/wind/DOOM-1.txt'; kept = open(p).read() if os.path.exists(p) else ''
ok('SELECT held, and a sound is saved under a name', r == 0 and all(q in kept for q in ('Instrument=15\n', 'DOOM=0.6 0.7', 'Growl=0.44\n', 'Key=3\n')) and 'Send MIDI' not in kept, str((r, kept[:300], os.listdir('presets') if os.path.isdir('presets') else 0)))
open('presets/wind/GLASS.txt', 'w').write('Instrument=11\nOwn 2=0.9\nTail=0.8\nSpace=0.7\nSend MIDI=3\nnonsense\nVibrato=99\n')
r, now = go(OPEN + 'ddda.b.mn'); ok('loaded: all of the sound, none of the set-up', now['Instrument'] == '11' and now['HALO'].split()[1] == '0.9' and now['HALO'].split()[4] == '0.8' and now['Space'] == '0.7' and now['Growl'] == '0' and now['Vibrato'] == '0.15' and now['Send MIDI'] == '1' and now['DOOM'].split()[0] == '0.6', str((r, now)))
r, now = go(OPEN + 'dda.uab.mn'); ok('and put back as it was', now['Instrument'] == '11' and now['HALO'].split()[1] == '0.9' and now['Space'] == '0.7', str((r, now['Instrument'], now['Space'])))
r, now = go(OPEN + 'dddx.d.x..x.b.mn'); ok('saved over only when asked twice', 'nonsense' in open('presets/wind/GLASS.txt').read() and r == 0)
r, now = go(OPEN + 'dddxx.y.lda' + '.b.mn'); f = sorted(os.listdir('presets/wind')); ok('saved over', 'nonsense' not in open('presets/wind/GLASS.txt').read() and 'Space=0.7' in open('presets/wind/GLASS.txt').read(), str(f))
r, now = go(OPEN + 'dddL' + '.L.b.mn'); ok('deleted when asked twice, and only that one', sorted(os.listdir('presets/wind')) == ['DOOM-1.txt'], str(sorted(os.listdir('presets/wind'))))
r, now = go(OPEN + 'ada' + '.b' + 'llllll'[:0] + '.mn', What_plays=2, Engine=3, Fold='0.35', **{'Fold moved by': '1 0.5', 'Mic: gate': '0.6'}); f = os.listdir('presets/synthesis') if os.path.isdir('presets/synthesis') else []; t = open('presets/synthesis/' + f[0]).read() if f else ''
ok('a mic sound keeps what moves its settings, in a folder of its own', f == ['POLYPHONIC-SYNTH-1.txt'] and 'Fold=0.35\n' in t and 'Fold moved by=1 0.5\n' in t and 'Mic: gate' not in t, str((f, t[:200])))
r, now = go(OPEN + 'dda.b.mn', What_plays=2, Engine=1, Fold=0); ok('and comes back with them', now.get('Fold') == '0.35' and now.get('Fold moved by') == '1 0.5' and now['Engine'] == '3', str((now.get('Fold'), now.get('Fold moved by'), now['Engine'])))
env['PN_SOUND'] = 'mic.f32'; r, now = go('.U...U..!..U..!..mn', What_plays=2); l = open('log', errors='replace').read(); band = lambda i: np.frombuffer(open('shot%d.ppm' % i, 'rb').read()[-640 * 480 * 3:], 'u1').reshape(480, 640, 3)[42:62, 14:18].mean((0, 1))
ok('an interface that goes is told on the screen and in the log, and so is its return', r == 0 and 'has left USB' in l and 'is back' in l and band(0)[0] > 200 and band(1)[0] < 60 and 'PLAY' in l, str((r, band(0), band(1))))
sys.exit(fails)
