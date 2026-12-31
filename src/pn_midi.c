#include "pn_midi.h"
#include <math.h>
#include <string.h>
static int c7(float x){ int v=(int)(x*127+.5f);return v<0?0:v>127?127:v; }
static int chan(const PmParams*p,int v){ return p->mode==PM_MPE?1+v:p->channel; }
static float loud(float lev){ float db=20*log10f(lev+1e-7f);db=(db+48)/42;return db<0?0:db>1?1:db; }   /* -48..-6 dB */
void pm_defaults(PmParams*p,int mode){ PmParams d={mode,0,mode==PM_MPE?48:2,3.6f,0,11,2,74,71,16,17,18};*p=d; }
void pm_init(Pm*m){ memset(m,0,sizeof *m);for(int i=0;i<PN_VOICES;i++){m->on[i]=-1;m->bend[i]=8192;m->press[i]=m->shine[i]=-1;}for(int i=0;i<PM_CCS;i++)m->cc[i]=m->num[i]=-1; }
static const float flo[2]={250,600},foct[2]={2,2.1f};       /* 250 to 1000 Hz, 600 to 2570 */
static float where(int i,float hz){ float x=log2f((hz>1?hz:1)/flo[i])/foct[i];return x<0?0:x>1?1:x; }
void pm_values(const Pm*m,const PnHeard*h,float o[PM_CCS]){ o[0]=m->vol;o[1]=h->air;o[2]=h->bright;o[3]=h->throat;o[4]=where(0,h->form[0]);o[5]=where(1,h->form[1]);o[6]=h->hiss; }
static void rpn(int ch,int n,int v,PmSend s,void*u){ s(u,0xb0|ch,101,0);s(u,0xb0|ch,100,n);s(u,0xb0|ch,6,v);s(u,0xb0|ch,38,0);s(u,0xb0|ch,101,127);s(u,0xb0|ch,100,127); }
void pm_setup(const PmParams*p,PmSend s,void*u){
    if(p->mode==PM_MPE){rpn(0,6,PN_VOICES,s,u);for(int v=0;v<PN_VOICES;v++)rpn(1+v,0,(int)p->bend_range,s,u);}
    else if(p->mode==PM_MONO)rpn(p->channel,0,(int)p->bend_range,s,u);
}
static void off(Pm*m,const PmParams*p,int v,PmSend s,void*u){ if(m->on[v]>=0)s(u,0x80|chan(p,v),m->on[v],64);m->on[v]=-1; }
void pm_off(Pm*m,const PmParams*p,PmSend s,void*u){ for(int v=0;v<PN_VOICES;v++)off(m,p,v,s,u); }
static void bend(Pm*m,const PmParams*p,int v,float semis,PmSend s,void*u){
    if(p->mode==PM_CHORD)return;
    float x=semis/p->bend_range;x=x<-1?-1:x>1?1:x;int b=8192+(int)lrintf(x*8191);
    int slot=p->mode==PM_MPE?v:0,d=b-m->bend[slot];if(d<0)d=-d;
    if(d*p->bend_range/8192.f<.015f)return;                /* under 1.5 cents: not worth the wire */
    m->bend[slot]=b;s(u,0xe0|chan(p,v),b&127,b>>7);
}
void pm_tick(Pm*m,const PmParams*p,const PnHeard*h,PmSend s,void*u){
    if(h->frame==m->frame)return;
    m->frame=h->frame;
    float vol=loud(h->level);m->vol+=(vol-m->vol)*(vol>m->vol?.7f:.4f);
    /* the CCs first: a note starts with its sound already set */
    int num[PM_CCS]={p->cc_volume,p->cc_breath,p->cc_bright,p->cc_throat,p->cc_jaw,p->cc_tongue,p->cc_hiss};float val[PM_CCS];pm_values(m,h,val);
    for(int i=0;i<PM_CCS;i++){if(num[i]!=m->num[i]){m->num[i]=num[i];m->cc[i]=-1;if(i==2)for(int c=0;c<PN_VOICES;c++)m->shine[c]=-1;}if(num[i]<0||(i&&i<6&&!h->n))continue;int v=c7(val[i]),d=v-m->cc[i];
        if(m->cc[i]<0||d>1||d<-1||(d&&(v==0||v==127))){m->cc[i]=v;s(u,0xb0|(p->mode==PM_MPE?0:p->channel),num[i],v);}}
    if(p->mode==PM_MPE&&num[2]>=0)for(int c=0;c<PN_VOICES;c++)if(h->hz[c]>0){int v=c7(h->shine[c]),d=v-m->shine[c];if(m->shine[c]<0||d>1||d<-1||(d&&(v==0||v==127))){m->shine[c]=v;s(u,0xb0|(1+c),num[2],v);}}      /* each note's own */
    int solo=-1;if(p->mode==PM_MONO){float b=0;for(int v=0;v<PN_VOICES;v++)if(h->hz[v]>0&&h->amp[v]*(m->on[v]>=0?1.3f:1)>b){b=h->amp[v]*(m->on[v]>=0?1.3f:1);solo=v;}}
    for(int v=0;v<PN_VOICES;v++)if(!(h->hz[v]>0)||(p->mode==PM_MONO&&v!=solo))off(m,p,v,s,u);
    for(int v=0;v<PN_VOICES;v++){
        if(!(h->hz[v]>0)||(p->mode==PM_MONO&&v!=solo))continue;
        float n=69+12*log2f(h->hz[v]/440);int near=(int)lrintf(n);
        m->still[v]=fabsf(n-m->prev[v])<.12f?m->still[v]+1:0;m->prev[v]=n;
        if(m->on[v]>=0){float d=n-m->on[v];
            if(fabsf(d)>p->bend_max||((p->steps||p->mode==PM_CHORD)&&fabsf(d)>.7f&&m->still[v]>=4))off(m,p,v,s,u);}
        if(m->on[v]<0&&near>=0&&near<128){
            bend(m,p,v,n-near,s,u);int vel=20+(int)(107*m->vol*(.5f+.5f*h->amp[v]));if(p->mode==PM_MPE){m->press[v]=c7(m->vol*h->amp[v]);s(u,0xd0|(1+v),m->press[v],-1);}s(u,0x90|chan(p,v),near,vel>127?127:vel);m->on[v]=near;}
        else if(m->on[v]>=0)bend(m,p,v,n-m->on[v],s,u);
        if(p->mode==PM_MPE){int pr=c7(m->vol*h->amp[v]),d=pr-m->press[v];if(d>1||d<-1){m->press[v]=pr;s(u,0xd0|(1+v),pr,-1);}}
    }
}
