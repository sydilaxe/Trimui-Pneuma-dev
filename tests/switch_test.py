# SPDX-License-Identifier: GPL-3.0-or-later
"""Changing engines, sounds, modes and settings while someone sings: the sound never stops for longer than half a second.  python3 tests/switch_test.py build/switch"""
import os, subprocess, sys, tempfile
import numpy as np
exe = os.path.abspath(sys.argv[1]); sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import players
T, B, _ = players.P['voice']; x = (T + B); x *= .25 / abs(x).max(); D = tempfile.mkdtemp(prefix='switch-'); x.astype('f4').tofile(D + '/x'); P = []
for n in (1, 2, 3): os.mkdir('%s/%d' % (D, n)); P.append(subprocess.Popen(['timeout', '100', exe, D + '/x', str(n)], cwd='%s/%d' % (D, n), stdout=subprocess.PIPE, stderr=subprocess.DEVNULL, text=True))
bad = 0
for n, p in enumerate(P, 1): o = p.communicate()[0]; k = p.returncode == 0 and o.strip().endswith('0 bad'); bad += not k; print('ok  ' if k else 'FAIL', '110 changes, run %d: the sound goes on' % n, '' if k else o[-900:])
sys.exit(bad > 0)
