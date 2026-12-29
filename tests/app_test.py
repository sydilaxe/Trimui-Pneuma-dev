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
