/* for tests: notes in.f32: the notes the synthesis effect is given, a line every 64 samples */
#include "../src/pn_fx.h"
#include <stdio.h>
#include <stdlib.h>
int main(int c,char**v){Pn*s=malloc(pn_size());Fx*x=malloc(sizeof*x);pn_init(s);fx_init(x);FxParams P={.resyn=0,.gate=.004f,.chords=1,.R={.speed=1,.detail=1}};if(c>3)P.lo=atof(v[2]),P.hi=atof(v[3]);if(c>4)P.chords=0;PnParams p={.listen=1,.gate=.004f};FILE*f=fopen(v[1],"rb");static float in[512],a[512],b[512],L[64],R[64];unsigned n=0;while(fread(in,4,512,f)==512){for(int i=0;i<512;i+=64){fx_play(x,&P,in+i,L,R,0,64);printf("%.3f %.3f %.3f %.3f\n",(float)x->note[0],(float)x->note[1],(float)x->note[2],(float)x->note[3]);}n+=512;if(P.chords)pn_process(s,&p,in,a,b,0,512),fx_listen(x,&P,s,n);}}
