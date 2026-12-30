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
env = dict(os.environ, SDL_VIDEODRIVER='dummy', SDL_AUDIODRIVER='dummy', PN_WINDOWED='1', PN_KEYS='!LrrLdddddddddddddd!')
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
run('..ddddr..mn'); s = open('pneuma.txt').read(); ok('0.6\'s filter settings are kept', all(q in s for q in ('Envelope opens filter=0.5\n', 'Envelope opens filter moved by=1 0.3\n', 'Envelope decay=0.6\n', 'Original sound=0.52')), s[-600:])
x.tofile('mic.f32'); env['PN_SOUND'] = 'mic.f32'; words = lambda i: np.frombuffer(open('shot%d.ppm' % i, 'rb').read()[-640 * 480 * 3:], 'u1').reshape(480, 640, 3)[10:34, 436:590]
ok('X records, plays and goes back to live, with a synth for an engine', run('..!x....!x....!x..!..mn') == 0); w = [(words(i) > 90).any() for i in range(4)]; ok('and says so', w == [False, True, True, False], str(w))
sys.exit(fails)
