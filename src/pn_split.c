#include "pn_split.h"
#include <math.h>
#include <string.h>
#define PI 3.14159265358979f
#define NB (PN_N/2+1)
#define MAXPK 80
#define PNEAR 5.5f
#define NDL 8
#define DLEN 8192
#define LB 426                   /* 5 kHz, in bins of the pitch window: where formants are looked for */
#define LO 18
typedef struct { float re, im; } C;
struct Pn {
    float ring[PN_WINDOW]; int w, fill;
    float srcring[PN_N];
    float ola[3][PN_N];              /* own tone, breath, replacement */
    float out[2][PN_HOP],fd[PN_FEEDS][PN_HOP];
    float win[PN_N], pwin[PN_WINDOW];
    C tw[PN_WINDOW/2]; 
    float smag[NB], held[NB]; int frozen; float hold_ph[NB];
    /* notes */
    float f[PN_VOICES], tf[PN_VOICES], amp[PN_VOICES], tamp[PN_VOICES]; int age[PN_VOICES], miss[PN_VOICES];
    float ph[PN_VOICES][3], vib, dph[4];
    float gateg,hum,hum2;
    unsigned rng;int reptail;
    /* breath hall */
    float dl[NDL][DLEN]; int dp; float lp[NDL];
    PnHeard heard; float bright,throat,airy,room[430],fx_,fy,fxx,fxy,fr2;int wait,noise,bare,known;
    float nfl[PN_WINDOW/2+1];
    float fm[2],fr[2][7],fsure,lcos[2*LB],oct[430];unsigned fat[2];
    float pmag[PN_WINDOW/2+1],psm[PN_WINDOW/2+1];
    C a[PN_WINDOW];
    float shine[PN_VOICES],shone[PN_VOICES];float all;unsigned shfr;
};
unsigned pn_size(void){ return sizeof(Pn); }
static float rnd(Pn*s){ s->rng=s->rng*1664525u+1013904223u; return (float)(s->rng>>8)/8388608.f-1.f; }
static float clampf(float x,float a,float b){ return x<a?a:x>b?b:x; }
static void fft(const Pn*s,C*a,int n,int inv){
    for(int i=1,j=0;i<n;i++){int b=n>>1;for(;j&b;b>>=1)j^=b;j^=b;if(i<j){C t=a[i];a[i]=a[j];a[j]=t;}}
    for(int len=2;len<=n;len<<=1){int h=len>>1,st=PN_WINDOW/len;
        for(int i=0;i<n;i+=len)for(int k=0;k<h;k++){C w=s->tw[k*st];if(inv)w.im=-w.im;
            C u=a[i+k],v=a[i+k+h];C t={v.re*w.re-v.im*w.im,v.re*w.im+v.im*w.re};
            a[i+k].re=u.re+t.re;a[i+k].im=u.im+t.im;a[i+k+h].re=u.re-t.re;a[i+k+h].im=u.im-t.im;}}
}
/* of real samples, already in a as pairs (re the even ones, im the odd): half the work. a[0..n/2] */
static void rfft(const Pn*s,C*a,int n){
    const int h=n/2,st=PN_WINDOW/n;fft(s,a,h,0);C z=a[0];a[0].re=z.re+z.im;a[0].im=0;a[h].re=z.re-z.im;a[h].im=0;
    for(int k=1;k<=h/2;k++){C p=a[k],q=a[h-k],w=s->tw[k*st];float er=.5f*(p.re+q.re),ei=.5f*(p.im-q.im),dr=.5f*(p.im+q.im),di=-.5f*(p.re-q.re),x=dr*w.re-di*w.im,y=dr*w.im+di*w.re;
        a[k].re=er+x;a[k].im=ei+y;a[h-k].re=er-x;a[h-k].im=y-ei;}
}
void pn_panic(Pn*s){
    memset(s->ola,0,sizeof s->ola);memset(s->out,0,sizeof s->out);memset(s->dl,0,sizeof s->dl);memset(s->lp,0,sizeof s->lp);
    memset(s->ring,0,sizeof s->ring);memset(s->smag,0,sizeof s->smag);memset(s->held,0,sizeof s->held);
    memset(s->amp,0,sizeof s->amp);memset(s->tamp,0,sizeof s->tamp);memset(s->srcring,0,sizeof s->srcring);
    s->frozen=0;s->gateg=0;
}
void pn_init(Pn*s){
    memset(s,0,sizeof *s);s->rng=12345;
    for(int i=0;i<PN_WINDOW/2;i++){s->tw[i].re=cosf(2*PI*i/PN_WINDOW);s->tw[i].im=-sinf(2*PI*i/PN_WINDOW);}
    for(int i=0;i<PN_N;i++)s->win[i]=.5f-.5f*cosf(2*PI*i/PN_N);
    for(int i=0;i<PN_WINDOW;i++)s->pwin[i]=.5f-.5f*cosf(2*PI*i/PN_WINDOW);
    for(int i=0;i<2*LB;i++)s->lcos[i]=cosf(PI*i/LB);
    for(int k=1;k<430;k++)s->oct[k]=log2f(k*(float)PN_RATE/PN_N);
    s->fm[0]=500;s->fm[1]=1500;
    s->fx_=.9f;s->fy=1.1f;s->fxx=.4f;s->fxy=-.2f;s->fr2=.2f;
}
/* a note on another's overtone, an octave or a twelfth over it. From all the first four of its overtones, and from all but the strongest: how far (a logarithm)
 * they have to stand over what the other notes would have there by themselves; the first and the second of them, at least this; none counts for more than the cap */
#define LIFT .55f
#define FIRST .25f
#define SECOND .25f
#define HIGH 700.f                      /* over this a chord's common overtones are often loud by themselves: a note there has to stand out by so much more */
#define MORE .4f
#define CAP 1.2f
#define LEAST .012f                    /* of the loudest: what can't be seen is taken to be this */
static float near_(const float*pf,const float*p,int np,float t,float w,float least){float x=least;for(int k=0;k<np;k++)if(fabsf(pf[k]-t)<w&&p[k]>x)x=p[k];return x;}
/* by how many times (a logarithm) the overtones of a note at u stand over what the notes there would have at those places by themselves: that is reckoned
 * from their overtones on either side. All of the first four together: one loud overtone alone isn't a note */
static float lifted(const float*pf,const float*p,int np,const float*nf,int nn,int skip,float u,float top){
    float sum=0,most=-9;int n=0;for(int o=1;o<=4;o++){const float t=u*o,lo=top*LEAST;if(t>4700)break;float e=lo*lo,m=near_(pf,p,np,t,t*.018f,lo);
        for(int v=0;v<nn;v++){if(v==skip)continue;const float f=nf[v],k=t/f;const int h=(int)(k+.5f);if(h<1||fabsf(k-h)>h*.018f)continue;const float w=f*h*.018f<f*.2f?f*h*.018f:f*.2f;
            float x=h==1?m:sqrtf(near_(pf,p,np,f*(h-1),w,lo)*(f*(h+1)<4900?near_(pf,p,np,f*(h+1),w,lo):near_(pf,p,np,f*(h-1),w,lo)));e+=x*x;}
        float r=.5f*logf(m*m/e);if((o==1&&r<FIRST)||(o==2&&r<SECOND))return 0;if(r>CAP)r=CAP;sum+=r;n++;if(r>most)most=r;}
    return n<2?0:n>2&&(sum-most)/(n-1)<.5f?0:sum/n;
}
#define THERE .02f                     /* of the loudest: a tone that counts */
/* tones that are no notes of their own. Reeds that sound together make the sums of their notes too, often louder than they are themselves: 560 and 666 Hz give 1226.
 * (Both must have overtones, or be loud enough: a faint difference tone under two notes would make the higher of them a sum.) And one at two or three times a tone that is plainly there
 * comes after it, however loud: how much it counts for */
static void upwards(const float*pf,const float*p,int np,float top,unsigned char*mix,float*first){
    unsigned char own[MAXPK]={0};for(int i=0;i<np;i++){mix[i]=0;first[i]=1;own[i]=p[i]>top*.06f;for(int h=2;h<=3&&!own[i];h++)own[i]=near_(pf,p,np,pf[i]*h,pf[i]*h*.008f,0)>top*THERE;
        for(int h=2;h<=3;h++)for(int j=0;j<np;j++)if(pf[j]>150&&fabsf(pf[j]*h-pf[i])<pf[i]*.012f&&p[j]>.05f*p[i]&&p[j]>.04f*top)first[i]=.4f;}
    for(int i=0;i<np;i++)if(pf[i]>300)for(int j=0;j<np&&!mix[i];j++)if(own[j]&&!mix[j]&&p[j]>top*THERE&&pf[j]>72&&pf[j]<pf[i]*.49f)for(int k=j+1;k<np;k++)if(own[k]&&!mix[k]&&p[k]>top*THERE&&fabsf(pf[j]+pf[k]-pf[i])<pf[i]*.008f){
        const float q=pf[i]/pf[j],r=pf[i]/pf[k];if(fabsf(q-rintf(q))<.015f*q||fabsf(r-rintf(r))<.015f*r)continue;mix[i]=1;break;}
}
int pn_pick(const float*pf,float*pa,int np,float*nf,float*na){
    float p0[MAXPK],top=0,first=0;int nn=0;if(np>MAXPK)np=MAXPK;memcpy(p0,pa,np*sizeof(float));for(int i=0;i<np;i++)if(pa[i]>top)top=pa[i];
    unsigned char mix[MAXPK];float after[MAXPK];upwards(pf,p0,np,top,mix,after);
    while(nn<PN_VOICES){
        float best=0,bf=0;int bi=-1;
        for(int i=0;i<np;i++){
            if(pf[i]<72||pf[i]>2200||pa[i]<=top*.01f||mix[i])continue;
            float sc=0,wsum=0,got=0;
            for(int h=1;h<=8;h++){float t=pf[i]*h;if(t>5900)break;float w=1.f/(float)h;wsum+=w;
                float b=0;for(int j=0;j<np;j++)if(fabsf(pf[j]-t)<t*.018f&&pa[j]>b)b=pa[j];
                if(b>0){sc+=w*sqrtf(b);got+=w;}}
            {const float g=got/wsum;sc*=.4f+.6f*g;}
            sc*=powf(pa[i]/top,.12f)*after[i];{int m=0;for(int k=0;k<nn;k++){const float q=pf[i]/nf[k],r=rintf(q);m|=r>1&&r<9&&fabsf(q-r)<.012f*r;}if(m)continue;}       /* an overtone of one that is found: that is looked into below */
            if(sc>best){best=sc;bf=pf[i];bi=i;}
        }
        if(bi<0)break;
        if(!nn)first=best;else if(best<first*.28f)break;
        nf[nn]=bf;na[nn++]=pa[bi];
        float a0=pa[bi];
        for(int h=1;h<=14;h++){float t=bf*h;for(int j=0;j<np;j++)if(fabsf(pf[j]-t)<t*.018f){
            float take=h==1?pa[j]:a0*1.5f; pa[j]=pa[j]>take?pa[j]-take:0;}}
    }
    /* a note at a whole multiple of another is most often that one's overtone: believed only if it lifts what it shares. And where one was hidden so, it is added */
    for(int i=0;i<nn;i++)for(int j=0;j<nn;j++){float q=nf[i]/nf[j];int h=(int)(q+.5f);if(i==j||h<2||h>8||fabsf(q-h)>h*.012f)continue;
        if(lifted(pf,p0,np,nf,nn,i,nf[i],top)<LIFT+(nf[i]>HIGH?MORE:0)){for(int k=i;k<nn-1;k++)nf[k]=nf[k+1],na[k]=na[k+1];nn--;i--;break;}}
    for(int j=0,had=nn;j<had;j++)for(int q=2;q<=3&&nn<PN_VOICES;q++){const float f=nf[j]*q;int k=0;for(;k<nn;k++)if(fabsf(nf[k]/f-1)<.03f)break;if(k<nn||f>2200)continue;
        if(lifted(pf,p0,np,nf,nn,-1,f,top)>LIFT+(f>HIGH?MORE:0)){float best=0,at=f;for(k=0;k<np;k++)if(fabsf(pf[k]-f)<f*.018f&&p0[k]>best)best=p0[k],at=pf[k];nf[nn]=at;na[nn++]=best;}}
    return nn;
}
/* ---- which notes: peaks, then the best-supported fundamental again and again ---- */
static void notes(Pn*s,float level){
    C*a=s->a;
    for(int i=0;i<PN_WINDOW;i+=2){a[i/2].re=s->ring[(s->w+i)&(PN_WINDOW-1)]*s->pwin[i];a[i/2].im=s->ring[(s->w+i+1)&(PN_WINDOW-1)]*s->pwin[i+1];}
    rfft(s,a,PN_WINDOW);
    static const float bin=(float)PN_RATE/PN_WINDOW;
    float m[520],pf[MAXPK],pa[MAXPK];int np=0;float top=0;
    for(int k=0;k<520;k++){m[k]=sqrtf(a[k].re*a[k].re+a[k].im*a[k].im);if(k>5&&m[k]>top)top=m[k];}
    for(int k=0;k<=PN_WINDOW/2;k++){float x=k<520?m[k]:sqrtf(a[k].re*a[k].re+a[k].im*a[k].im);s->pmag[k]=x;s->psm[k]+=(x-s->psm[k])*.6f;}
    for(int k=6;k<518&&np<MAXPK;k++)if(m[k]>m[k-1]&&m[k]>=m[k+1]&&m[k]>top*.012f){
        /* stands clear of what is round it: breath makes peaks too, but low ones */
        float fl=0;for(int j=-9;j<=9;j++)if(j<-3||j>3){int q=k+j;if(q>0&&q<520)fl+=m[q];}
        if(m[k]<2.0f*fl/12.f)continue;
        float l=logf(m[k-1]+1e-12f),c=logf(m[k]+1e-12f),r=logf(m[k+1]+1e-12f),d=.5f*(l-r)/(l-2*c+r-1e-12f);
        pf[np]=(k+d)*bin;pa[np]=m[k];if(m[k]/(s->nfl[k]+1e-9f)>=PNEAR||pf[np]>2200)np++;}
    float nf[PN_VOICES],na[PN_VOICES];int nn=level>.0015f?pn_pick(pf,pa,np,nf,na):0;
    int used[PN_VOICES]={0};
    for(int v=0;v<PN_VOICES;v++){                         /* a voice keeps its note, bends and all */
        int b=-1;float bd=.075f;
        if(s->tamp[v]>0||s->age[v])for(int i=0;i<nn;i++)if(!used[i]){float d=fabsf(logf(nf[i]/s->tf[v]));if(d<bd){bd=d;b=i;}}
        if(b>=0){used[b]=1;s->tf[v]=nf[b];s->age[v]++;s->miss[v]=0;s->tamp[v]=s->age[v]>=2?na[b]:0;}
        else if(s->age[v]>2&&s->miss[v]<3)s->miss[v]++;
        else{s->age[v]=0;s->tamp[v]=0;}
    }
    for(int i=0;i<nn;i++)if(!used[i])for(int v=0;v<PN_VOICES;v++)if(!s->age[v]&&s->amp[v]<.02f){
        s->tf[v]=s->f[v]=nf[i];s->age[v]=1;s->miss[v]=0;s->tamp[v]=0;break;}
    float t=1e-9f;for(int v=0;v<PN_VOICES;v++)if(s->tamp[v]>t)t=s->tamp[v];
    for(int v=0;v<PN_VOICES;v++)if(s->tamp[v]>0)s->tamp[v]=sqrtf(s->tamp[v]/t);
}
/* ---- formants: the outline over the partials, an all-pole fit to it, and the fit's first two peaks ---- */
static void formants(Pn*s,float ease,float note){
    float p[LB+1],f0=0;int nv=0;static const float bin=(float)PN_RATE/PN_WINDOW;
    for(int v=0;v<PN_VOICES;v++)if(s->tamp[v]>0){nv++;if(!f0||s->tf[v]<f0)f0=s->tf[v];}
    if(note>0)f0=note,nv=1;
    if(!nv)return;
    if(nv==1){                                            /* one note: its partials joined up, so that the gaps between them aren't seen */
        float lk=0,ll=0;int k=0;
        for(int h=1;k<=LB;h++){float c=h*f0/bin;int a=(int)(c-2),b=(int)(c+3);float x=1e-9f;for(int j=a<1?1:a;j<=b&&j<=PN_WINDOW/2;j++)if(s->pmag[j]>x)x=s->pmag[j];
            float l=logf(x);if(h==1)ll=l,lk=0;
            for(;k<=LB&&k<=c;k++)p[k]=expf(2*(ll+(l-ll)*(k-lk)/(c-lk)));
            lk=c;ll=l;}
    }else for(int k=0;k<=LB;k++)p[k]=s->psm[k]*s->psm[k];
    double r[LO+1]={0},a[LO+1]={1},e;
    for(int k=1;k<LB;k++){float w=p[k]*(1.9409f-1.94f*s->lcos[k]);for(int j=0,q=0;j<=LO;j++){r[j]+=w*s->lcos[q];q+=k;if(q>=2*LB)q-=2*LB;}}
    e=r[0]=r[0]*1.0001+1e-12;
    for(int i=1;i<=LO;i++){double q=r[i];for(int j=1;j<i;j++)q+=a[j]*r[i-j];q=-q/e;double t[LO+1];for(int j=1;j<i;j++)t[j]=a[j]+q*a[i-j];for(int j=1;j<i;j++)a[j]=t[j];a[i]=q;e*=1-q*q;if(!(e>0))return;}
    float y0=0,y1=0,pk[6];int n=0;
    for(int k=10;k<300&&n<6;k++){float re=1,im=0;for(int j=1,q=k;j<=LO;j++){re+=a[j]*s->lcos[q];im+=a[j]*s->lcos[q+LB/2<2*LB?q+LB/2:q-3*LB/2];q+=k;if(q>=2*LB)q-=2*LB;}
        float y=re*re+im*im;if(k>11&&y1<y0&&y1<=y){float d=.5f*(y0-y)/(y0-2*y1+y+1e-20f);pk[n++]=(k-1+d)*bin;}y0=y1;y1=y;}
    float f1=0,f2=0;for(int i=0;i<n;i++)if(!f1&&pk[i]>200&&pk[i]<1050)f1=pk[i];else if(f1&&!f2&&pk[i]>550)f2=pk[i];
    int lost=f1>600&&f2>2200;if(lost)f2=0;                 /* no mouth is so: the second one is hidden in the first */
    /* the harmonics of a high note are too far apart to show where a formant is: the fit then hops from one to the next. So the higher the note,
     * the longer it has to say so; and a single frame, or a small wobble, never moves it */
    float hi=clampf(log2f(f0/200)/1.4f,0,1),rate=.4f*powf(.06f,hi);if(nv>1)rate*=.4f;rate*=ease;if(rate>.8f)rate=.8f;s->fsure+=((hi>.6f?0:1-hi)*(lost?.4f:1)-s->fsure)*.1f;if(hi>.75f)return;       /* over 400 Hz there is nothing to go by: they stay */
    for(int q=0;q<2;q++){float f=q?f2:f1;if(!f)continue;s->fr[q][s->fat[q]++%7]=f;int c=s->fat[q]<7?s->fat[q]:7;float t[7];for(int i=0;i<c;i++){int j=i;for(;j>0&&t[j-1]>s->fr[q][i];j--)t[j]=t[j-1];t[j]=s->fr[q][i];}
        float d=log2f(t[c/2]/s->fm[q]),dead=.02f+.06f*hi;d=d>dead?d-dead:d<-dead?d+dead:0;d*=rate;s->fm[q]*=powf(2,clampf(d,-.08f*ease,.08f*ease));}
}
static float blep(float p,float d){ if(p<d){p/=d;return p+p-p*p-1;} if(p>1-d){p=(p-1)/d;return p*p+p+p+1;} return 0; }
static void source(Pn*s,const PnParams*P,float*o){
    for(int i=0;i<PN_HOP;i++){
        float y=0;s->vib+=5.1f/PN_RATE;if(s->vib>1)s->vib-=1;
        float vb=1+.0022f*sinf(2*PI*s->vib);
        int nv=P->drone>0?3:PN_VOICES;
        for(int v=0;v<nv;v++){
            float f,g;
            if(P->drone>0){static const float r[3]={1,1.5f,2};f=P->drone*r[v];g=v==2?.5f:1;}
            else{s->f[v]+=(s->tf[v]-s->f[v])*.004f;s->amp[v]+=(s->tamp[v]-s->amp[v])*(s->tamp[v]>s->amp[v]?.004f:.0012f);f=s->f[v];g=s->amp[v];}
            if(g<1e-4f||f<20)continue;
            float z=0;static const float det[3]={1,1.0031f,.9966f};
            int no=P->kind==PN_BOW?3:P->kind==PN_REED?1:2;
            for(int u=0;u<no;u++){
                float d=f*vb*det[u]/PN_RATE;if(P->kind==PN_GLASS&&u==1)d=2.756f*f/PN_RATE;
                float p=s->ph[v][u]+=d;if(p>=1)p=s->ph[v][u]-=1;
                if(P->kind==PN_BOW)z+=.4f*(2*p-1-blep(p,d));
                else if(P->kind==PN_REED){float q=p+.72f;if(q>=1)q-=1;z+=.5f*((2*p-1-blep(p,d))-(2*q-1-blep(q,d)));}
                else z+=u?.35f*sinf(2*PI*p):sinf(2*PI*p)+.3f*sinf(4*PI*p)+.12f*sinf(6*PI*p);
            }
            y+=z*g;
        }
        o[i]=y+1e-5f*rnd(s);
    }
}
static void envelope(const float*p,float*e,float width){   /* a smooth outline of a spectrum, by power */
    static _Thread_local float c[NB+1];c[0]=0;for(int k=0;k<NB;k++)c[k+1]=c[k]+p[k]*p[k];
    for(int k=0;k<NB;k++){int h=(int)(width+k*.06f);int l=k-h<0?0:k-h,r=k+h>=NB?NB-1:k+h;e[k]=sqrtf((c[r+1]-c[l])/(r-l+1)+1e-14f);}
}
static void frame(Pn*s,const PnParams*P){
    float lev=0;for(int i=PN_HOP-1;i>=0;i--){float x=s->ring[(s->w-1-i)&(PN_WINDOW-1)];s->hum+=(x-s->hum)*.0125f;x-=s->hum;s->hum2+=(x-s->hum2)*.0125f;x-=s->hum2;lev+=x*x;}      /* without what is under 95 Hz: mains, wind, handling */
    lev=sqrtf(lev/PN_HOP);
    float gt=P->gate<=0||lev>P->gate?1:lev<P->gate*.6f?0:s->gateg;s->gateg+=(gt-s->gateg)*(gt>s->gateg?.6f:.15f);
    notes(s,lev);
    s->noise=P->mute||P->hiss>.7f?s->noise+1:0;s->wait=s->noise>33?0:s->noise?4:s->wait>0?s->wait-1:0;      /* until it has left the window. Longer than 350 ms isn't an s, but the sound itself */
    memmove(s->srcring,s->srcring+PN_HOP,(PN_N-PN_HOP)*sizeof(float));if(P->listen)memset(s->srcring+PN_N-PN_HOP,0,PN_HOP*sizeof(float));else source(s,P,s->srcring+PN_N-PN_HOP);
    C*a=s->a;static _Thread_local C X[NB],S[NB];static _Thread_local float m[NB],fl[NB],tone[NB],br[NB],e[NB],es[NB],sm[NB];
    /* input and source in one transform: the real part and the imaginary part */
    if(P->listen){for(int i=0;i<PN_N;i+=2){const float*q=s->ring;int j=s->w+PN_WINDOW-PN_N+i;a[i/2].re=q[j&(PN_WINDOW-1)]*s->win[i];a[i/2].im=q[(j+1)&(PN_WINDOW-1)]*s->win[i+1];}
        rfft(s,a,PN_N);for(int k=0;k<NB;k++){m[k]=sqrtf(a[k].re*a[k].re+a[k].im*a[k].im);s->smag[k]+=(m[k]-s->smag[k])*.55f;}}
    else{for(int i=0;i<PN_N;i++){a[i].re=s->ring[(s->w+PN_WINDOW-PN_N+i)&(PN_WINDOW-1)]*s->win[i];a[i].im=s->srcring[i]*s->win[i];}
    fft(s,a,PN_N,0);
    for(int k=0;k<NB;k++){C p=a[k],q=a[(PN_N-k)&(PN_N-1)];X[k].re=.5f*(p.re+q.re);X[k].im=.5f*(p.im-q.im);S[k].re=.5f*(p.im+q.im);S[k].im=-.5f*(p.re-q.re);
        m[k]=sqrtf(X[k].re*X[k].re+X[k].im*X[k].im);sm[k]=sqrtf(S[k].re*S[k].re+S[k].im*S[k].im);
        s->smag[k]+=(m[k]-s->smag[k])*.55f;}}
    /* breath: the level between the partials. Every 4th bin, the lower 30 % of those round it */
    enum{W=15,PB=PN_WINDOW/2+1};static _Thread_local float pfl[PB+4],pt[PB+2];float last=0;int pk=0;
    float b[2*W+1];int n=0,lo=1,hi=0;                /* kept in order from one to the next: only those that come and go are moved */
    for(int k=0;k<PB+3;k+=4){int kk=k<PB?k:PB-1,l1=kk-W<1?1:kk-W,h1=kk+W>=PB?PB-1:kk+W;
        for(;lo<l1;lo++){float x=s->psm[lo];int i=0,e=n-1;while(i<e){int c=(i+e)/2;if(b[c]<x)i=c+1;else e=c;}n--;for(;i<n;i++)b[i]=b[i+1];}
        while(hi<h1){float x=s->psm[++hi];int i=n++;while(i>0&&b[i-1]>x){b[i]=b[i-1];i--;}b[i]=x;}
        float v=b[(int)(n*.3f)]*1.28f;
        if(!k){last=v;pfl[0]=v;}
        for(int q=pk+1;q<=kk;q++)pfl[q]=last+(v-last)*(q-pk)/(float)(kk-pk);
        last=v;pk=kk;}
    memcpy(s->nfl,pfl,sizeof s->nfl);
    static _Thread_local float t[NB];
    for(int k=0;k<PB;k++)pt[k]=clampf((s->psm[k]/(pfl[k]+1e-9f)-1.9f)/1.8f,0,1);
    for(int k=0;k<NB;k++){int q=2*k;float x=pt[q];if(q>0&&pt[q-1]>x)x=pt[q-1];if(q<PB-1&&pt[q+1]>x)x=pt[q+1];t[k]=x;fl[k]=pfl[q]*.7071f;}
    const int all=P->listen?430:NB;                                    /* only listening: no further than the breath is measured */
    for(int k=0;k<all;k++){float g=t[k];if(k>0&&t[k-1]*.9f>g)g=t[k-1]*.9f;if(k<NB-1&&t[k+1]*.9f>g)g=t[k+1]*.9f;
        float under=fl[k]/(m[k]+1e-9f);if(under>1)under=1;             /* the breath beneath a partial stays breath */
        float b=1-g+g*under;br[k]=b;tone[k]=sqrtf(clampf(1-b*b,0,1));}
    {   float pt0=0,pb=0,num=0,den=0,mx=0,tn=0,td=0,an=0,ad=1e-12f;
        for(int k=3;k<430;k++){float p=m[k]*m[k],b=br[k]*br[k]*p;if(s->gateg<.05f)s->room[k]+=(p-s->room[k])*.03f;{float q=2*s->room[k];pb+=b>q?b-q:0;}pt0+=p-b;float hz=k*(float)PN_RATE/PN_N,o=s->oct[k];num+=(p-b)*o;den+=p-b;an+=p*o;ad+=p;
            if(hz>350&&hz<3200){float w=(p-b)*hz*hz;tn+=w*o;td+=w;}}
        (void)mx;float f0=0;for(int v=0;v<PN_VOICES;v++)if(s->tamp[v]>0&&(f0==0||s->tf[v]<f0))f0=s->tf[v];if(P->note>0)f0=P->note;
        /* octaves of overtones above the lowest note: fewer for a higher one, by as much as this player's have been, and against how far theirs go up and down.
         * With a scale given, by as much as recordings of many instruments have been, and the same sound always reads the same. Without:
         * what is usual is learned in the first seconds of playing, and goes on being learned, slower */
        const int tune=f0>0&&s->airy<.75f;s->bare=tune||s->gateg<.5f?0:s->bare+1;float br0=s->bare>8&&!s->wait?clampf((an/ad-8.2f)/4.7f,0,1):s->bright;      /* with no note for a while: where the middle of it all is, 300 Hz to 8 kHz */
        if(tune&&den>0&&s->gateg>.5f&&!s->wait){float x=log2f(f0/110),y=num/den-log2f(f0),w=s->known<1600?1.f/(s->known+++80):.0006f,dx=x-s->fx_,dy=y-s->fy,a=clampf((s->fxy-.05f)/(s->fxx+.1f),-1.1f,.1f),e=dy-a*dx;
            br0=P->light>P->dark?clampf((y+P->per*x-P->dark)/(P->light-P->dark),0,1):clampf(.5f+e/(3.2f*sqrtf(s->fr2)),0,1);s->fx_+=dx*w;s->fy+=dy*w;s->fxx+=(dx*dx-s->fxx)*w;s->fxy+=(dx*dy-s->fxy)*w;e*=e;if(e>4*s->fr2)e=4*s->fr2;s->fr2+=(e-s->fr2)*w;s->fr2=clampf(s->fr2,.01f,.5f);}
        float th=td>0?clampf((tn/td-log2f(400))/2.8f,0,1):s->throat,ai=sqrtf(pb/(pb+pt0+1e-9f));
        s->bright+=(br0-s->bright)*.35f;if(!s->wait)s->throat+=(th-s->throat)*.35f;s->airy+=(ai-s->airy)*.35f;if(!s->wait)formants(s,P->marks>0?P->marks:1,P->note);
        PnHeard*h=&s->heard;h->n=0;h->level=s->gateg>.5f?lev:0;h->bright=s->bright;h->throat=s->throat;h->air=s->airy;h->form[0]=s->fm[0];h->form[1]=s->fm[1];h->sure=s->fsure;h->hiss=P->hiss;h->frame++;
        for(int v=0;v<PN_VOICES;v++){h->hz[v]=s->tamp[v]>0&&h->level>0&&!P->mute?s->tf[v]:0;h->amp[v]=s->tamp[v];h->n+=h->hz[v]>0;}
    }
    if(P->listen){memset(s->out,0,sizeof s->out);memset(s->fd,0,sizeof s->fd);return;}
    /* tone: own sound, reshaped, against the source wearing its outline */
    static _Thread_local float tm[NB];for(int k=0;k<NB;k++)tm[k]=m[k]*tone[k];
    if(P->freeze){if(!s->frozen){memcpy(s->held,tm,sizeof tm);for(int k=0;k<NB;k++)s->hold_ph[k]=atan2f(X[k].im,X[k].re);s->frozen=1;}}else s->frozen=0;
    const float*use=s->frozen?s->held:tm;
    envelope(use,e,9);envelope(sm,es,9);
    float ratio=powf(2.f,P->body*.8f),src=clampf(P->source,0,1);
    float gt0=cosf(clampf(P->air*2-1,0,1)*PI/2),gb0=sinf(clampf(P->air*2,0,1)*PI/2);
    float own=cosf(src*PI/2),rep=sinf(src*PI/2),p0=0,p1=0;
    static _Thread_local C T[NB],B[NB],Q[NB];
    for(int k=0;k<NB;k++){
        float q=k/ratio;int i=(int)q;float en=i<NB-1?e[i]+(e[i+1]-e[i])*(q-i):0;
        float g=clampf(en/(e[k]+1e-7f),0,16);
        C x;
        if(s->frozen){s->hold_ph[k]+=2*PI*k*PN_HOP/PN_N+.35f*rnd(s);x.re=use[k]*cosf(s->hold_ph[k]);x.im=use[k]*sinf(s->hold_ph[k]);}
        else{x.re=X[k].re*tone[k];x.im=X[k].im*tone[k];}
        float sg=en/(es[k]+1e-4f);if(sg>4)sg=4;sg*=s->frozen||P->drone>0||s->amp[0]+s->amp[1]+s->amp[2]+s->amp[3]>.05f;
        p0+=use[k]*use[k];
        T[k].re=own*g*x.re;T[k].im=own*g*x.im;Q[k].re=rep*sg*S[k].re;Q[k].im=rep*sg*S[k].im;
        {float u=T[k].re+Q[k].re,w=T[k].im+Q[k].im;p1+=u*u+w*w;}
        B[k].re=X[k].re*br[k];B[k].im=X[k].im*br[k];
    }
    float lg=clampf(sqrtf((p0+1e-9f)/(p1+1e-9f)),.25f,4)*gt0;     /* the same loudness whatever the sticks do */
    float og=(2.f/3.f)/PN_N;
    for(int k=0;k<NB;k++){T[k].re*=lg*og;T[k].im*=lg*og;Q[k].re*=lg*og;Q[k].im*=lg*og;B[k].re*=gb0*og;B[k].im*=gb0*og;}
    Q[0].im=Q[NB-1].im=T[0].im=T[NB-1].im=B[0].im=B[NB-1].im=0;
    for(int k=0;k<NB;k++){a[k].re=T[k].re-B[k].im;a[k].im=T[k].im+B[k].re;if(k&&k<NB-1){C*z=&a[PN_N-k];z->re=T[k].re+B[k].im;z->im=-T[k].im+B[k].re;}}
    fft(s,a,PN_N,1);
    for(int i=0;i<PN_N;i++){s->ola[0][i]+=a[i].re*s->win[i];s->ola[1][i]+=a[i].im*s->win[i];}
    if(rep>1e-4f||s->reptail){s->reptail=rep>1e-4f?4:s->reptail-1;
        for(int k=0;k<NB;k++){a[k]=Q[k];if(k&&k<NB-1){a[PN_N-k].re=Q[k].re;a[PN_N-k].im=-Q[k].im;}}
        fft(s,a,PN_N,1);for(int i=0;i<PN_N;i++)s->ola[2][i]+=a[i].re*s->win[i];}
    static const int len[NDL]={2473,2879,3331,3803,4409,5003,5903,7129};
    for(int i=0;i<PN_HOP;i++){
        float g0=s->frozen?1:s->gateg,rp=s->ola[2][i],tn=s->ola[0][i]+rp,b=s->ola[1][i],in=b*P->hall*.9f,sum=0,d[NDL];
        for(int j=0;j<NDL;j++){d[j]=s->dl[j][(s->dp-len[j])&(DLEN-1)];s->lp[j]+=(d[j]-s->lp[j])*.55f;d[j]=s->lp[j];sum+=d[j];}
        for(int j=0;j<NDL;j++)s->dl[j][s->dp]=(d[j]-sum*(2.f/NDL))*.965f+(j&1?-in:in);
        s->dp=(s->dp+1)&(DLEN-1);
        float wl=(d[0]+d[2]+d[4]+d[6])*.7f,wr=(d[1]+d[3]+d[5]+d[7])*.7f;
        float dry=(tn+b*(1-.6f*P->hall));
        float L=(s->frozen?dry:dry*s->gateg)+wl,R=(s->frozen?dry:dry*s->gateg)+wr;
        s->fd[PN_TONE][i]=(tn-rp)*g0;s->fd[PN_BREATH][i]=b*s->gateg;s->fd[PN_REPL][i]=rp*g0;s->fd[PN_DRY][i]=s->ring[(s->w+PN_WINDOW-PN_N-PN_HOP+PN_HOP+i)&(PN_WINDOW-1)];
        s->out[0][i]=tanhf(L*.8f)*1.25f;s->out[1][i]=tanhf(R*.8f)*1.25f;
    }
    for(int j=0;j<3;j++){memmove(s->ola[j],s->ola[j]+PN_HOP,(PN_N-PN_HOP)*sizeof(float));memset(s->ola[j]+PN_N-PN_HOP,0,PN_HOP*sizeof(float));}
}
void pn_process(Pn*s,const PnParams*P,const float*in,float*L,float*R,float*const*feed,int n){
    for(int i=0;i<n;i++){float x=in[i];if(!(x>-8&&x<8))x=0;
        L[i]=s->out[0][s->fill];R[i]=s->out[1][s->fill];
        if(feed)for(int j=0;j<PN_FEEDS;j++)if(feed[j])feed[j][i]=s->fd[j][s->fill];
        s->ring[s->w]=x;s->w=(s->w+1)&(PN_WINDOW-1);
        if(++s->fill==PN_HOP){s->fill=0;frame(s,P);}}
}
int pn_partials(const Pn*s,float*f,float*a,float*nz,float*rms){
    float e=0;for(int i=0;i<PN_WINDOW;i++){float x=s->ring[(s->w+i)&(PN_WINDOW-1)];e+=x*x*s->pwin[i];}*rms=sqrtf(e*2/PN_WINDOW);
    const float*m=s->pmag;static const float bin=(float)PN_RATE/PN_WINDOW;float top=0;int n=0;for(int k=4;k<900;k++)if(m[k]>top)top=m[k];
    for(int k=4;k<900&&n<PN_PARTIALS;k++)if(m[k]>m[k-1]&&m[k]>=m[k+1]&&m[k]>top*.0015f&&m[k]>3.f*s->nfl[k]){
        if((k>8&&m[k]<m[k-3]*1.2f)||m[k]<m[k+3]*1.2f)continue;                          /* a side lobe, not a partial */
        float l=logf(m[k-1]+1e-12f),c=logf(m[k]+1e-12f),r=logf(m[k+1]+1e-12f),d=.5f*(l-r)/(l-2*c+r-1e-12f);f[n]=(k+d)*bin;a[n++]=expf(c-.25f*(l-r)*d)*(4.f/PN_WINDOW);}
    for(int b=0;b<PN_NBANDS;b++){int k0=(int)(PN_NLOW*powf(2,.5f*b)/bin+.5f),k1=(int)(PN_NLOW*powf(2,.5f*(b+1))/bin+.5f);float p=0;for(int k=k0;k<k1&&k<=PN_WINDOW/2;k++)p+=s->nfl[k]*s->nfl[k];nz[b]=sqrtf(2*p/(.375f*PN_WINDOW))/sqrtf(PN_WINDOW);}
    return n;
}
void pn_harmonics(const Pn*s,float f,float*a,int n){
    for(int h=0;h<n;h++){float c=f*(h+1)*PN_WINDOW/PN_RATE;int k=(int)(c-1),e=(int)(c+2.5f);float x=0;for(;k<=e&&k<PN_WINDOW/2;k++)if(k>0&&s->psm[k]>x)x=s->psm[k];a[h]=x*(4.f/PN_WINDOW);}
}
void pn_bands(const Pn*s,float*o,int n,float lo,float hi){
    float r=powf(hi/lo,1.f/n),f=lo;
    for(int i=0;i<n;i++,f*=r){int a=(int)(f*PN_WINDOW/PN_RATE+.5f),b=(int)(f*r*PN_WINDOW/PN_RATE+.5f);if(a<1)a=1;if(b<=a)b=a+1;float x=0;for(int k=a;k<b&&k<=PN_WINDOW/2;k++)if(s->psm[k]>x)x=s->psm[k];
        float d=1+(20*log10f(x*(4.f/PN_WINDOW)+1e-7f)+6)/72;o[i]=clampf(d,0,1);}
}
const PnHeard *pn_heard(const Pn*s){return &s->heard;}
/* ---- each note's own brightness: its overtones, told from the others'. One that two notes share is divided as the overtones each has to itself,
 * on either side of it, say; a note with none to itself (the upper of an octave) has what the others leave ---- */
#define SH_H 128
#define SH_TOP 10000.f
#ifndef SH_NEAR
#define SH_NEAR 2.5f              /* bins: closer than this, two overtones are one peak */
#endif
void pn_shine(Pn*s,const PnParams*P,PnHeard*h){
    static const float bin=(float)PN_RATE/PN_WINDOW;float pw[PN_VOICES][SH_H+1],ex[PN_VOICES][SH_H+1];unsigned char own[PN_VOICES][SH_H+1];int nh[PN_VOICES]={0},any[PN_VOICES]={0},n=0;
    if(s->shfr==h->frame){memcpy(h->shine,s->shine,sizeof h->shine);return;}
    const float was=s->all;s->all=h->bright;s->shfr=h->frame;
    for(int v=0;v<PN_VOICES;v++)n+=h->hz[v]>0;
    if(n<2){for(int v=0;v<PN_VOICES;v++){const float f=h->hz[v],d=f>0&&s->shone[v]>0&&fabsf(s->shone[v]/f-1)<.04f?(s->shine[v]-was)*.65f:0;h->shine[v]=s->shine[v]=h->bright+d;s->shone[v]=f;}return;}       /* one note: all of it is its own. After a chord, without a jump */
    for(int v=0;v<PN_VOICES;v++)if(h->hz[v]>0){const float f=h->hz[v];int m=(int)(SH_TOP/f);nh[v]=m=m>SH_H?SH_H:m;
        for(int k=1;k<=m;k++){const float t=f*k,c=t/bin;float w=1.2f+.004f*c;const float lim=.4f*f/bin;w=w>4?4:w;w=w>lim?lim:w;int a=(int)ceilf(c-w),b=(int)(c+w);float x=0;for(int j=a<1?1:a;j<=b&&j<PN_WINDOW/2;j++)if(s->pmag[j]>x)x=s->pmag[j];
            const float fl=1.9f*s->nfl[(int)(c+.5f)];x=x*x-fl*fl;pw[v][k]=x>0?x:0;own[v][k]=1;
            for(int u=0;u<PN_VOICES;u++)if(u!=v&&h->hz[u]>0){const float q=rintf(t/h->hz[u]);if(q>=1&&fabsf(q*h->hz[u]-t)<SH_NEAR*bin)own[v][k]=0;}
            any[v]+=own[v][k];}}
    for(int v=0;v<PN_VOICES;v++)if(any[v]){int lo=0;float sx=0,sy=0,sxx=0,sxy=0,sw=0,g0;       /* past the last it has to itself: as they fall */
        for(int k=1;k<=nh[v];k++)if(own[v][k]&&pw[v][k]>0){const float lx=log2f((float)k),ly=log2f(pw[v][k]),w=1.f/k;sw+=w;sx+=w*lx;sy+=w*ly;sxx+=w*lx*lx;sxy+=w*lx*ly;}
        {const float d=sw*sxx-sx*sx;g0=d>.02f*sw*sw?clampf((sw*sxy-sx*sy)/d,-6,0):-2;}
        for(int k=1;k<=nh[v];k++){if(own[v][k]){ex[v][k]=pw[v][k];lo=k;continue;}
            int up=k+1;while(up<=nh[v]&&!own[v][up])up++;
            if(lo&&up<=nh[v]){const float g=log2f((float)k/lo)/log2f((float)up/lo);ex[v][k]=expf((1-g)*logf(pw[v][lo]+1e-12f)+g*logf(pw[v][up]+1e-12f));}else{const int o=lo?lo:up;ex[v][k]=pw[v][o]*powf((float)k/o,g0);}}}
    for(int v=0;v<PN_VOICES;v++){if(!nh[v])continue;const float f=h->hz[v];float e=0,c=0;
        for(int k=1;k<=nh[v];k++){float x=pw[v][k];
            if(!own[v][k]){float oth=0;int with=0;for(int u=0;u<PN_VOICES;u++)if(u!=v&&nh[u]){const int q=(int)(f*k/h->hz[u]+.5f);if(q>=1&&q<=nh[u]&&fabsf(q*h->hz[u]-f*k)<SH_NEAR*bin){if(any[u])oth+=ex[u][q];else with=1;}}
                x=any[v]?with&&x>ex[v][k]+oth?ex[v][k]:x*ex[v][k]/(ex[v][k]+oth+1e-12f):x>oth?x-oth:0;}
            e+=x;c+=x*log2f((float)k);}
        float to=h->bright;
        if(e>1e-9f){const float x=log2f(f/110),y=c/e;to=P->light>P->dark?(y+P->per*x-P->dark)/(P->light-P->dark):.5f+(y-s->fy-clampf((s->fxy-.05f)/(s->fxx+.1f),-1.1f,.1f)*(x-s->fx_))/(3.2f*sqrtf(s->fr2));to=clampf(to,0,1);}
        if(!(s->shone[v]>0)||fabsf(s->shone[v]/f-1)>.04f)s->shine[v]=h->bright;       /* a new note starts with the brightness of it all */
        s->shone[v]=f;s->shine[v]+=(to-s->shine[v])*.35f;}
    for(int v=0;v<PN_VOICES;v++){if(!(h->hz[v]>0))s->shone[v]=0,s->shine[v]=h->bright;h->shine[v]=s->shine[v];}
}
