# SPDX-License-Identifier: GPL-3.0-or-later
"""The engines rebuilt from DM48 Engine against the patch itself: the level in each third of an octave, breath soft and full, knobs as they come.
tests/dm48_ref.txt was measured from the patch's own .pd files (in libpd, one voice, note 57)."""
import os, subprocess, sys, tempfile
import numpy as np
os.chdir(os.path.dirname(os.path.dirname(os.path.abspath(__file__)))); D = tempfile.mkdtemp(); bad = 0
def bands(y, sr):
    s = y[int(sr):int(1.9 * sr)]; S = np.abs(np.fft.rfft(s * np.hanning(len(s)))) ** 2 / len(s) ** 2; f = np.fft.rfftfreq(len(s), 1 / sr); e = 50 * 2 ** (np.arange(28) / 3)
    return np.array([10 * np.log10(S[(f >= a) & (f < b)].sum() + 1e-12) for a, b in zip(e[:-1], e[1:])])
if __name__ == '__main__':
    subprocess.run(['cc', '-O2', '-g', '-fsanitize=address,undefined', '-o', 'build/dm48', 'tests/dm48.c', 'src/pn_dm48.c', '-lm'], check=True)
    for l in open('tests/dm48_ref.txt'):
        if l[0] == '#': continue
        w = l.split(); subprocess.run(['build/dm48', w[1], D + '/o', '57', w[2], *w[3:7]], check=True); m, r = bands(np.fromfile(D + '/o', 'f4'), 48000), np.array(w[7:], float); use = r > r.max() - 40; d = abs(m - r)[use]
        k = np.median(d) < 3.6 and abs(10 * np.log10((10 ** (m / 10)).sum() / (10 ** (r / 10)).sum())) < 2.5; bad += not k; print('ok  ' if k else 'FAIL', '%-7s breath %s: as in the patch, within %.1f dB in most bands' % (w[0].upper(), w[2], np.median(d)))
    print(bad and '%d FAILED' % bad or 'all passed'); sys.exit(bad > 0)
