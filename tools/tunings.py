"""The tunings Pneuma has built in, from their ratios and tempered fifths: writes src/pn_tunings.inc; --check compares.  python3 tools/tunings.py [--check]"""
import os,sys
from fractions import Fraction as F
from math import log2
cents=lambda r:1200*log2(r)
ratios=lambda s:[cents(F(x)) for x in s.split()]
comma=cents(F(3**12,2**19))
def fifths(size):
    """a chain from C, Eb to G#; size(i): the fifth from place i (-3 Eb ... 0 C ... 8 G#) to the next, in cents"""
    o=[0]*12;up=0
    for i in range(8):up+=size(i);o[7*(i+1)%12]=up%1200
    dn=0
    for i in range(-1,-4,-1):dn-=size(i);o[7*i%12]=dn%1200
    return o
P=cents(F(3,2))
T={'just, 5-limit':ratios('1 16/15 9/8 6/5 5/4 4/3 45/32 3/2 8/5 5/3 9/5 15/8'),
'just, 7-limit':ratios('1 16/15 9/8 7/6 5/4 21/16 45/32 3/2 8/5 5/3 7/4 15/8'),
'harmonics 16 to 32':ratios('1 17/16 9/8 19/16 5/4 21/16 11/8 3/2 13/8 27/16 7/4 15/8'),
'pythagorean':fifths(lambda i:P),
'meantone, 1/4 comma':fifths(lambda i:cents(5)/4),
'werckmeister III':fifths(lambda i:P-comma/4*(i in(0,1,2,5))),
'vallotti':fifths(lambda i:P-comma/6*(i in(-1,0,1,2,3,4))),
'rast (3rd, 7th 1/4 flat)':[100*i-50*(i in(4,11)) for i in range(12)],
'bayati (2nd 1/4 flat)':[100*i-50*(i==2) for i in range(12)]}
out=''.join('    {"%s", {%s}},\n'%(n,', '.join('%gf'%round(c-100*i,2) if '.' in '%g'%round(c-100*i,2) else '%g'%round(c-100*i,2) for i,c in enumerate(v))) for n,v in T.items())
p=os.path.join(os.path.dirname(os.path.abspath(__file__)),'../src/pn_tunings.inc')
if '--check' in sys.argv:
    k=open(p).read()==out;print('ok   the tunings are what their ratios say' if k else 'FAIL src/pn_tunings.inc is not what tools/tunings.py makes');sys.exit(not k)
open(p,'w').write(out);print(out,end='')
