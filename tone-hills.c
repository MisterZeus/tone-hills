/* This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, You can obtain one at https://mozilla.org/MPL/2.0/.
 *
 * Tone Hills: a real-time picture of sound, built around hearing.
 * One file, no libraries, no allocation. All state is in the struct S.
 * Inspired by the README and conference demo of LibQuincy by Demetri Spanos;
 * written from scratch, as no LibQuincy source has been published.
 *
 * Use: th_init(rate); write samples to th_in(0), th_in(1); th_feed(n);
 *      th_render(...); read RGBA pixels from th_pixels().
 */
#define N     768              /* bands, 72 per octave, 6 per semitone */
#define PER   72.0f
#define F0    13.75f           /* lowest band, Hz: an A, so bands line up with the notes */
#define HOP   256              /* samples between analysis steps */
#define LINES 512              /* remembered history lines */
#define NT    32               /* tracked peaks */
#define NS    128              /* semitone slots */
#define PAST  512              /* steps of note memory, about 41 s */
#define CTX   10               /* steps compared when looking for a repeat */
#define MAXIN 8192
#define MAXW  1600
#define MAXH  1200
#define REG   13               /* gain regions, one per 64 bands */
#define API(n) __attribute__((export_name(#n), visibility("default")))
typedef unsigned char u8;
typedef unsigned int u32;
typedef float v8 __attribute__((vector_size(32)));

enum { PEAKS=1, HISTORY=2, HARMONY=4, AURORA=8, PULSES=16, STEREO=32, FUTURE=64, NEWNESS=128 };

typedef struct {
  float pos, str; int age, miss, tied;
  float at, move;              /* where it was last seen, and how far it had moved */
  float clear, rough; int sure;/* how far it stands above its surroundings, how jerkily it moves, and whether it is a real note */
  float home, wander;          /* where it has been lately, and how far it strays from there */
} Track;

static struct {
  /* filter bank: two resonators in series per band and per ear */
  float cr[N], ci[N], g[N];
  float z[2][4][N];
  float weight[N], smooth[N], freq[N];
  int wait[N];                 /* steps a peak must last before it counts as a note */
  float in[2][MAXIN];
  /* per band results */
  float e[2][N];               /* smoothed energy, left and right */
  float s[N], prev[N];         /* weighted magnitude */
  float y[N];                  /* height after gain control, 0 to 1 */
  float hab[N];                /* the part the listener has got used to */
  float side[N];               /* -1 left, +1 right */
  float tie[N];                /* 1 between two notes that harmonise */
  float reg[REG+1], global, slow;
  float low, high, lowMax, highMax;
  Track tr[NT];
  float past[PAST][NS], norm[PAST], future[NS], usual[NS];
  int pastN, step, fill, apart;
  float pair[CTX][PAST];       /* how alike each recent step is to each earlier one */
  u32 lines;
  float rate, dt;
  /* history, packed to bytes: level, peak, side, tie */
  u8 hist[LINES][N][4], pulse[LINES][2];
  u32 tint[LINES][MAXW]; int tintFor[LINES];   /* the same lines as pixels, and whether they are up to date */
  float shown[5];
  /* drawing scratch */
  int ix[MAXW]; float fx[MAXW], cy[MAXW], ch[MAXW], cs[MAXW], ct[MAXW], cp[MAXW], cf[MAXW], slope[MAXW], flat[MAXW]; u32 body[MAXW];
  u32 band[N+1], sky[MAXW]; int fi[MAXW];
  u32 px[MAXW*MAXH];
} S;

/* ---- the little maths needed, so that there is no C library ---- */
void *memset(void *d, int c, unsigned long n){ volatile u8 *p=d; while(n--) *p++=(u8)c; return d; }
static float sqrtf_(float x){ return __builtin_sqrtf(x); }
static float minf(float a,float b){ return a<b?a:b; }
static float maxf(float a,float b){ return a>b?a:b; }
static float clamp(float x){ return minf(maxf(x,0),1); }
static float absf(float x){ return x<0?-x:x; }
static double exp_(double x){           /* accurate; used for set-up and decay rates */
  double t=1,s=1; int k=0; while(x>.5||x<-.5){ x*=.5; k++; }
  for(int i=1;i<12;i++){ t*=x/i; s+=t; }
  while(k--) s*=s;
  return s;
}
static void sincos_(double x,double*s,double*c){
  double a=1,b=x,t=x,q=x*x; int i; *s=x; *c=1; (void)b;
  for(i=1;i<14;i++){ a*=-q/((2*i-1)*(2*i)); *c+=a; t*=-q/((2*i)*(2*i+1)); *s+=t; }
}
static float log2f_(float x){
  union{float f;u32 i;}u={x}; float e=(float)((int)(u.i>>23)-127); u.i=(u.i&0x7fffff)|0x3f800000;
  float m=u.f; return e+(-2.153620f+m*(3.047884f+m*(-1.051875f+m*.158248f)));
}
static float powf_(float x,float p){ return (float)exp_(.6931472*p*log2f_(maxf(x,1e-12f))); }
static float follow(float sec){ return 1-(float)exp_(-S.dt/sec); }

/* ---- set-up ---- */
API(th_in) float *th_in(int c){ return S.in[c&1]; }
API(th_pixels) u32 *th_pixels(void){ return S.px; }
API(th_height) float *th_height(void){ return S.y; }
API(th_future) float *th_future(void){ return S.future; }
API(th_past) float *th_past(void){ return S.past[(S.pastN+PAST-1)%PAST]; }
API(th_side) float *th_side(void){ return S.side; }
API(th_steps) int th_steps(void){ return S.pastN; }
API(th_pulse) float th_pulse(int c){ return c?S.high:S.low; }
API(th_ties) int th_ties(void){ int n=0; for(int i=0;i<NT;i++) n+=S.tr[i].tied; return n; }

/* How many more decibels each pitch needs to sound as loud as 1,000 Hz, at the level of
 * talking: the 60 phon curve of ISO 226:2003. The two end rows lie outside the standard;
 * they only carry on the trend, as hearing falls away fast at both ends. */
static const float HEAR[][2]={{10,68},
  {20,49.5f},{25,44.2f},{31.5f,39.1f},{40,34.2f},{50,30.0f},{63,25.9f},{80,22.1f},{100,18.7f},{125,15.6f},{160,12.5f},
  {200,9.9f},{250,7.5f},{315,5.4f},{400,3.5f},{500,2.1f},{630,0.8f},{800,-0.1f},{1000,0.0f},{1250,2.2f},{1600,3.2f},
  {2000,-0.0f},{2500,-2.7f},{3150,-3.6f},{4000,-2.4f},{5000,0.9f},{6300,6.4f},{8000,11.7f},{10000,13.2f},{12500,8.6f},
  {24000,60}};
static float match=.4f;                    /* 0 ignores the curve, 1 follows it fully; kept through th_init */

static void weigh(void){
  int j=0; for(int k=0;k<N;k++){
    float f=S.freq[k]; while(f>HEAR[j+1][0]) j++;
    float t=log2f_(f/HEAR[j][0])/log2f_(HEAR[j+1][0]/HEAR[j][0]), d=HEAR[j][1]+t*(HEAR[j+1][1]-HEAR[j][1]);
    S.weight[k]=S.g[k]>0?2*(float)exp_(-.115129255*match*d):0;
  }
}
/* the level that counts as loud near band k */
static float around(int k){ float p=k/64.f; int r=(int)p; float t=p-r; return maxf(.55f*S.global+.45f*maxf(S.reg[r]*(1-t)+S.reg[r+1]*t,.08f*S.global),.002f); }

/* Change how closely the picture matches hearing. What is on show is redrawn to suit, so it works while paused too. */
API(th_match) void th_match(float to){
  float was[N],ref[N],old[REG+1]={0},now[REG+1]={0},a=1e-9f,b=1e-9f;
  match=clamp(to); if(!(S.rate>0)) return;
  for(int k=0;k<N;k++){ was[k]=S.weight[k]; ref[k]=around(k); }
  weigh();
  for(int k=0;k<N;k++) if(was[k]>0){
    int r=(k+32)/64; float g=S.weight[k]/was[k]; old[r]=maxf(old[r],S.s[k]); a=maxf(a,S.s[k]);
    S.s[k]*=g; S.prev[k]*=g; now[r]=maxf(now[r],S.s[k]); b=maxf(b,S.s[k]);
  }
  float all=b/a, base=powf_(all,-.33f); S.global*=all; S.slow*=all;
  for(int r=0;r<=REG;r++) if(old[r]>1e-9f) S.reg[r]*=now[r]/old[r];
  for(int k=0;k<N;k++) if(was[k]>0){
    float y=minf(S.y[k],.999f), v=y/sqrtf_(1-y*y)*base*S.weight[k]/was[k]*sqrtf_(ref[k]/around(k)), n=v/sqrtf_(1+v*v);
    S.hab[k]*=n/maxf(y,1e-6f); S.y[k]=n;
  }
  for(int i=0;i<NT;i++) if(S.tr[i].str>0) S.tr[i].str=S.y[(int)S.tr[i].pos];
}

API(th_init) void th_init(float rate){
  memset(&S,0,(unsigned long)((char*)S.px-(char*)&S));
  S.rate=rate; S.dt=HOP/rate;
  for(int k=0;k<N;k++){
    float f=F0*(float)exp_(.69314718056*k/PER); S.freq[k]=f;
    if(f>rate*.48f){ continue; }                     /* above what this rate can hold */
    /* Width in Hz: proportional to pitch in the bass, levelling off higher up. */
    float bw=.1f*f/(1+f/700)+.008f*f+1.2f;
    S.wait[k]=(int)maxf(16,400/bw);
    double r=exp_(-3.14159265*bw/rate),s,c,w=6.283185307179586*f/rate;
    sincos_(w,&s,&c);
    S.cr[k]=(float)(r*c); S.ci[k]=(float)(r*s); S.g[k]=(float)(1-r);
    S.smooth[k]=1-(float)exp_(-S.dt/maxf(.7f/f,.003f));
  }
  weigh();
  S.global=.01f; S.slow=.03f; S.lowMax=S.highMax=.02f;
  for(int i=0;i<=REG;i++) S.reg[i]=.01f;
}

/* ---- the filter bank ---- */
static void bank(int from,int n,int ears){
  for(int c=0;c<ears;c++){
    const float *x=S.in[c]+from;
    for(int k=0;k<N;k+=8){
      if(!(S.g[k]>0)) break;
      v8 cr=*(v8*)(S.cr+k), ci=*(v8*)(S.ci+k), g=*(v8*)(S.g+k);
      v8 a=*(v8*)(S.z[c][0]+k), b=*(v8*)(S.z[c][1]+k), d=*(v8*)(S.z[c][2]+k), e=*(v8*)(S.z[c][3]+k), t;
      for(int i=0;i<n;i++){
        t=a*cr-b*ci+g*(x[i]+1e-10f); b=a*ci+b*cr; a=t;    /* the tiny offset avoids slow denormals */
        t=d*cr-e*ci+g*a; e=d*ci+e*cr+g*b; d=t;
      }
      *(v8*)(S.z[c][0]+k)=a; *(v8*)(S.z[c][1]+k)=b; *(v8*)(S.z[c][2]+k)=d; *(v8*)(S.z[c][3]+k)=e;
    }
  }
}

/* ---- peaks: found, then followed from step to step ---- */
static void peaks(void){
  int seen[NT]={0};
  for(int k=4;k<N-4;k++){
    float v=S.y[k];
    if(v<.045f||v<S.y[k-1]||v<=S.y[k+1]||v<S.y[k-3]||v<S.y[k+3]) continue;
    float lo=v,hi=v;                                /* how far it stands clear on each side */
    for(int j=k-1;j>=0&&j>k-50&&S.y[j]<=v;j--) lo=minf(lo,S.y[j]);
    for(int j=k+1;j<N&&j<k+50&&S.y[j]<=v;j++) hi=minf(hi,S.y[j]);
    if(v-maxf(lo,hi)<maxf(.015f,.13f*v)) continue;
    float a=S.y[k-1],b=S.y[k+1],p=k+.5f*(a-b)/(a-2*v+b-1e-9f);
    int best=-1,free=-1; float bd=4.5f,weak=9;
    for(int i=0;i<NT;i++){
      if(S.tr[i].str>0){ float d=absf(S.tr[i].pos-p); if(!seen[i]&&d<bd){bd=d;best=i;} }
      if(!seen[i]&&S.tr[i].str<weak){weak=S.tr[i].str;free=i;}
    }
    if(best>=0){ Track*t=S.tr+best; float move=p-t->at;
      t->rough+=.06f*(absf(move-t->move)-t->rough); t->clear+=.06f*((v-maxf(lo,hi))/v-t->clear); t->at=p; t->move=move;
      t->home+=.03f*(p-t->home); t->wander+=.03f*(absf(p-t->home)-t->wander);
      t->pos+=.45f*(p-t->pos); t->str+=.4f*(v-t->str); t->age++; t->miss=0; seen[best]=1; }
    else if(free>=0&&weak<v){ S.tr[free]=(Track){.pos=p,.str=v,.age=1,.at=p,.rough=1,.home=p}; seen[free]=1; }
  }
  for(int i=0;i<NT;i++) if(!seen[i]&&S.tr[i].str>0){ S.tr[i].str*=.86f; if(++S.tr[i].miss>8) S.tr[i]=(Track){0}; }
}

/* ---- harmony: real notes that sit at a consonant distance ----
 * Noise is full of passing bumps, and some always happen to be a third or a fifth apart. But they are shallow and
 * jump about, while notes stand clear and move smoothly, even with vibrato. So a peak has to earn its place, and
 * keeps it until it is clearly gone. Bass resonators are slow, so noise changes slowly there too, and looks more like
 * a note: low peaks have to last longer, about 0.3 s at 50 Hz. Tuned with a recording made on a train. */
static void harmony(void){
  static const float good[]={3,4,5,7,8,9,12};
  int o[NT],n=0; float want[N];
  for(int i=0;i<NT;i++){ Track *t=S.tr+i; t->tied=0; t->sure=t->age>=S.wait[(int)t->pos]&&t->clear-.6f*t->rough-.05f*t->wander>(t->sure?.1f:.2f); if(t->sure&&t->str>.075f){ int j=n++; while(j>0&&S.tr[o[j-1]].pos>S.tr[i].pos){o[j]=o[j-1];j--;} o[j]=i; } }
  for(int k=0;k<N;k++) want[k]=0;
  for(int i=0;i<n;i++) for(int j=i+1;j<n;j++){
    Track *a=S.tr+o[i],*b=S.tr+o[j]; float d=(b->pos-a->pos)/6;
    if(d>12.4f) break;
    int hit=0; for(int q=0;q<7;q++) if(absf(d-good[q])<.32f) hit=1;
    if(hit){ a->tied=b->tied=1; for(int k=(int)(a->pos+.5f);k<=(int)(b->pos+.5f);k++) want[k]=1; break; }
  }
  float u=follow(.025f); for(int k=0;k<N;k++) { S.tie[k]+=u*(want[k]-S.tie[k]); if(S.tie[k]<1e-6f) S.tie[k]=0; }
}

/* ---- anticipation: find earlier moments like this one, see what came next ---- */
static void anticipate(void){
  int t=S.pastN%PAST; float *v=S.past[t],q=0;
  for(int i=0;i<NS;i++) v[i]=0;
  for(int i=0;i<NT;i++) if(S.tr[i].age>8&&S.tr[i].str>.06f){ int s=(int)(S.tr[i].pos/6+.5f); if(s<NS) v[s]=maxf(v[s],S.tr[i].str); }
  for(int i=0;i<NS;i++) q+=v[i]*v[i];
  S.norm[t]=q; int now=S.pastN%CTX, seen=S.pastN<PAST?S.pastN:PAST-1; S.pastN++;
  for(int lag=8;lag<=seen;lag++){ float *z=S.past[(t-lag+PAST)%PAST],d=0; if(q>0) for(int i=0;i<NS;i++) d+=v[i]*z[i]; S.pair[now][lag]=d; }
  if(q<=0){ for(int i=0;i<NS;i++) S.future[i]*=.8f; return; }
  /* two guesses: the notes this piece keeps using, and what followed the closest earlier moments */
  for(int i=0;i<NS;i++) S.usual[i]+=.006f*(v[i]-S.usual[i]);
  static float sim[PAST]; float best=0,sum=0,out[NS]={0},nu=1e-6f,no=1e-6f,nv=0; int have=S.pastN<PAST-8?S.pastN:PAST-8;
  for(int lag=8;lag<have-CTX;lag++){
    float dot=0,a=1e-6f,b=1e-6f;
    for(int c=0;c<CTX;c++){ float w=1-.07f*c; dot+=w*S.pair[(now-c+CTX)%CTX][lag]; a+=w*S.norm[(t-c+PAST)%PAST]; b+=w*S.norm[(t-c-lag+2*PAST)%PAST]; }
    sim[lag]=dot/sqrtf_(a*b); best=maxf(best,sim[lag]);
  }
  for(int lag=8;lag<have-CTX;lag++){
    float w=sim[lag]/(best+1e-6f); if(w<.75f) continue;
    w*=w; w*=w; w*=w; w*=w; sum+=w;
    for(int h=4;h<=6;h++){ float *z=S.past[(t-lag+h+PAST)%PAST]; for(int i=0;i<NS;i++) out[i]+=w*z[i]; }
  }
  for(int i=0;i<NS;i++){ nu+=S.usual[i]*S.usual[i]; no+=out[i]*out[i]; nv+=v[i]*v[i]; }
  nu=.45f/sqrtf_(nu); no=sum>0?(.35f+.65f*best)/sqrtf_(no):0; nv=.3f/sqrtf_(nv+1e-6f);
  for(int i=0;i<NS;i++) S.future[i]+=.6f*(.8f*(nu*S.usual[i]+no*out[i]+nv*v[i])-S.future[i]);
}

/* ---- one analysis step, every HOP samples ---- */
static void step(void){
  float reg[REG+1]={0},top=0,fl=0,fh=0;
  for(int k=0;k<N;k++){
    float a=S.z[0][2][k],b=S.z[0][3][k],c=S.z[1][2][k],d=S.z[1][3][k],u=S.smooth[k];
    S.e[0][k]+=u*(a*a+b*b-S.e[0][k]); S.e[1][k]+=u*(c*c+d*d-S.e[1][k]);
    S.s[k]=S.weight[k]*sqrtf_(.5f*(S.e[0][k]+S.e[1][k])+1e-20f);
  }
  /* gain control: overall, by region, and very slowly for the whole piece */
  for(int k=0;k<N;k++){ float v=S.s[k]; int r=(k+32)/64; reg[r]=maxf(reg[r],v); top=maxf(top,v); }
  float up=follow(.03f),down=follow(2.5f);
  S.global+=(top>S.global?up:down)*(top-S.global);
  for(int r=0;r<=REG;r++){ float v=reg[r]; S.reg[r]+=(v>S.reg[r]?up:down)*(v-S.reg[r]); }
  if(top>.0015f) S.slow+=follow(top>S.slow?3.f:12.f)*(top-S.slow);
  float base=1.15f*powf_(maxf(S.slow,.003f),-.33f), rel=follow(.09f), att=follow(.007f), use=follow(.35f), lean=follow(.06f);
  for(int k=0;k<N;k++){
    float v=base*S.s[k]/sqrtf_(around(k));
    v=v/sqrtf_(1+v*v);
    float rise=S.s[k]-S.prev[k]; S.prev[k]=S.s[k];
    if(rise>0){ if(S.freq[k]<180) fl+=rise; else if(S.freq[k]>1800) fh+=rise; }
    S.y[k]+=(v>S.y[k]?att:rel)*(v-S.y[k]);
    S.hab[k]+=use*(S.y[k]-S.hab[k]); S.hab[k]=minf(S.hab[k],S.y[k]);
    float l=sqrtf_(S.e[0][k]),q=sqrtf_(S.e[1][k]),d=(q-l)/(q+l+1e-5f);
    S.side[k]+=lean*(d-S.side[k]);
  }
  float fade=follow(4.f);
  S.lowMax=maxf(fl,S.lowMax-fade*(S.lowMax-.02f)); S.highMax=maxf(fh,S.highMax-fade*(S.highMax-.02f));
  S.low=maxf(S.low*.9f,clamp((fl/S.lowMax-.4f)*1.9f)); S.high=maxf(S.high*.86f,clamp((fh/S.highMax-.4f)*1.9f));
  peaks(); harmony();
  if(S.step%15==0) anticipate();
  if(S.step++&1){
    u32 l=S.lines++%LINES; u8 (*h)[4]=S.hist[l];
    for(int k=0;k<N;k++){ h[k][0]=(u8)(255*clamp(S.y[k])); h[k][1]=0; h[k][2]=(u8)(127.5f+127*S.side[k]); h[k][3]=(u8)(255*S.tie[k]); }
    for(int i=0;i<NT;i++) if(S.tr[i].age>5){ float a=clamp(S.tr[i].str*2.2f)*clamp((S.tr[i].age-5)/8.f); int m=(int)S.tr[i].pos;
      for(int k=m-2;k<=m+3;k++) if(k>=0&&k<N){ float d=absf(k-S.tr[i].pos),w=255*a*clamp(1.7f-d); if(w>h[k][1]) h[k][1]=(u8)w; } }
    S.tintFor[l]=-1;
    S.pulse[l][0]=(u8)(255*S.low); S.pulse[l][1]=(u8)(255*S.high);
  }
}

API(th_feed) void th_feed(int n){
  int i=0; if(n>MAXIN) n=MAXIN;
  while(i<n){
    int m=HOP-S.fill, same=1; if(m>n-i) m=n-i;
    for(int k=i;k<i+m;k++) same&=S.in[0][k]==S.in[1][k];
    /* A microphone is usually mono. Once both ears have matched for a second, one is worked out and copied. */
    S.apart=same?(S.apart>m?S.apart-m:0):(int)S.rate;
    if(S.apart) bank(i,m,2); else { bank(i,m,1); __builtin_memcpy(S.z[1],S.z[0],sizeof S.z[0]); }
    i+=m; S.fill+=m; if(S.fill==HOP){ S.fill=0; step(); }
  }
}

/* ---- drawing, straight to pixels ---- */
static inline u32 rgb(float r,float g,float b){ return 0xff000000u|(u32)minf(b,255)<<16|(u32)minf(g,255)<<8|(u32)minf(r,255); }

/* The three colours, for the hills, the glow and the history: middle, stronger on the left, stronger on the right. */
static const float INK[3][3][3]={{{28,58,255},{243,58,255},{28,223,255}},{{20,34,243},{250,34,243},{20,230,243}},{{20,40,238},{245,40,238},{20,225,238}}};
static float ink[3][3][3]; static int inked;

/* Turn every colour the same number of degrees round the colour wheel. Yellows and greens look far
 * brighter than blue, so they are toned down to keep the white tips clear. */
API(th_hue) void th_hue(float deg){
  while(deg<0) deg+=360;
  while(deg>=360) deg-=360;
  for(int u=0;u<3;u++) for(int j=0;j<3;j++){
    const float *a=INK[u][j]; float *o=ink[u][j], r=a[0],g=a[1],b=a[2],hi=maxf(r,maxf(g,b)),lo=minf(r,minf(g,b)),d=hi-lo,h;
    if(deg==0){ o[0]=r; o[1]=g; o[2]=b; continue; }
    h=(b>=r&&b>=g)?4+(r-g)/d:(r>=g)?(g-b)/d:2+(b-r)/d;
    h+=deg/60; while(h<0) h+=6; while(h>=6) h-=6;
    for(int c=0;c<3;c++){ float x=h-2*c; if(x>3) x-=6; if(x<-3) x+=6; o[c]=lo+d*clamp(2-absf(x)); }
    float l=.2126f*powf_(o[0]/255,2.2f)+.7152f*powf_(o[1]/255,2.2f)+.0722f*powf_(o[2]/255,2.2f), most=j?.62f:.34f;
    if(l>most){ float k=powf_(most/l,.4545f); for(int c=0;c<3;c++) o[c]*=k; }
  }
  inked=1; for(int l=0;l<LINES;l++) S.tintFor[l]=-1;
}
/* the colour for a sound this far to the left (m) or right (c), one channel at a time */
static inline float mix(int u,int ch,float m,float c){ return ink[u][0][ch]+m*(ink[u][1][ch]-ink[u][0][ch])+c*(ink[u][2][ch]-ink[u][0][ch]); }

/* colour one history line; done once, unless the switches change */
static u32 *tint(int l,int on,int W,int edge){
  u32 *o=S.band, *line=S.tint[l]; on&=PEAKS|HARMONY|STEREO; if(S.tintFor[l]==on) return line;
  S.tintFor[l]=on; float ps=(on&PEAKS)?1.f/255:0,ts=(on&HARMONY)?1.f/255:0,ds=(on&STEREO)?1.f/127.5f:0;
  for(int k=S.ix[edge];k<=S.ix[W-1-edge]+1;k++){
    u8 *h=S.hist[l][k]; float lv=h[0]/255.f,pk=h[1]*ps*.8f,ti=h[3]*ts,d=(h[2]-127.5f)*ds, m=clamp((-d-.16f)*1.6f), c=clamp((d-.16f)*1.6f);
    float v=minf(minf(lv*(.5f+1.2f*lv),.8f)+.5f*ti*(.7f+lv),1), r=3+v*mix(2,0,m,c), g=4+v*mix(2,1,m,c), b=12+v*mix(2,2,m,c);
    o[k]=rgb(r+pk*(225-r),g+pk*(232-g),b+pk*(240-b));
  }
  for(int x=edge;x<W-edge;x++){ u32 p=o[S.ix[x]],q=o[S.ix[x]+1],f=(u32)S.fi[x],e=256-f;
    line[x]=0xff000000u|((((p&0xff00ff)*e+(q&0xff00ff)*f)>>8)&0xff00ff)|((((p&0xff00)*e+(q&0xff00)*f)>>8)&0xff00); }
  return line;
}

API(th_render) void th_render(int W,int H,float lo,float hi,int on,float secs){
  if(!inked) th_hue(0);
  if(W>MAXW)W=MAXW; if(H>MAXH)H=MAXH;
  int hist=on&HISTORY, edge=(on&PULSES)?W/60+3:0, base=hist?(int)(H*.47f):(int)(H*.86f), strip=H/26+4, lineH=H/200+2;
  float view[5]={W,H,lo,hi,edge}; int moved=0; for(int i=0;i<5;i++){ moved|=view[i]!=S.shown[i]; S.shown[i]=view[i]; }
  if(moved) for(int l=0;l<LINES;l++) S.tintFor[l]=-1;
  float a=PER*log2f_(lo/F0), b=PER*log2f_(hi/F0), full=base-strip*1.6f, x0=edge, xs=(float)(W-2*edge);
  for(int x=0;x<W;x++){
    float k=a+(b-a)*(x-x0+.5f)/xs; k=minf(maxf(k,1),N-3.01f); int i=(int)k; float t=k-i;
    S.ix[x]=i; S.fx[x]=t; S.fi[x]=(int)(256*t);
    float p=S.y[i-1],q=S.y[i],r=S.y[i+1],s=S.y[i+2];          /* smooth curve through the bands */
    S.cy[x]=full*maxf(0,q+.5f*t*(r-p+t*(2*p-5*q+4*r-s+t*(3*(q-r)+s-p))));
    S.ch[x]=(on&NEWNESS)?minf(S.cy[x],full*(S.hab[i]*(1-t)+S.hab[i+1]*t)):S.cy[x];
    float d=S.side[i]*(1-t)+S.side[i+1]*t; d=absf(d)<.16f?0:(d<0?d+.16f:d-.16f)*1.6f;
    S.cs[x]=(on&STEREO)?maxf(-1,minf(1,d)):0;
    S.ct[x]=(on&HARMONY)?S.tie[i]*(1-t)+S.tie[i+1]*t:0; S.cp[x]=0; S.cf[x]=0;
  }
  for(int x=0;x<W;x++){ float d=S.cy[x+1<W?x+1:x]-S.cy[x?x-1:0]; S.slope[x]=1/sqrtf_(1+.25f*d*d); }
  /* below this height a column is one plain colour, so it needs no blending */
  for(int x=edge;x<W-edge;x++){ float d=S.cs[x],m=maxf(0,-d),c=maxf(0,d); S.flat[x]=minf(S.ch[x],S.cy[x]-.5f/S.slope[x]); S.body[x]=rgb(mix(0,0,m,c),mix(0,1,m,c),mix(0,2,m,c)); }
  float pb=xs/(b-a);
  for(int i=0;i<NT;i++) if(S.tr[i].age>5&&S.tr[i].str>0){ float c=x0+(S.tr[i].pos-a)*pb,w=maxf(1.2f,pb*1.1f),v=clamp(S.tr[i].str*2.4f)*clamp((S.tr[i].age-5)/8.f);
    for(int x=(int)(c-w-1);x<=(int)(c+w+1);x++) if(x>=edge&&x<W-edge) S.cp[x]=maxf(S.cp[x],v*clamp(w-absf(x-c)+.5f)*(S.tr[i].tied&&(on&HARMONY)?2.f:1.f)); }
  if(on&FUTURE) for(int s=0;s<NS;s++) if(S.future[s]>.12f){ float c=x0+(s*6-a)*pb,w=maxf(1.5f,pb*1.5f),v=clamp((S.future[s]-.12f)*2.2f);
    for(int x=(int)(c-w-1);x<=(int)(c+w+1);x++) if(x>=edge&&x<W-edge) S.cf[x]=maxf(S.cf[x],v*clamp(w-absf(x-c)+.5f)); }
  float L=(on&PULSES)?S.low:0,R=(on&PULSES)?S.high:0;
  /* the glow is the same on every row, so it is worked out once and copied */
  float tall=0;
  for(int x=0;x<W;x++){
    float d=S.cs[x],m=maxf(0,-d),c=maxf(0,d),v=0; tall=maxf(tall,S.cy[x]);
    if(on&AURORA){ v=S.cy[x]/full; v=minf((.13f+v)*v*2.1f,.8f); }
    S.sky[x]=(x<edge||x>=W-edge)?rgb(3,4,12):rgb(3+v*mix(1,0,m,c),4+v*mix(1,1,m,c),12+v*mix(1,2,m,c));
  }
  for(int yy=0;yy<base;yy++){
    u32 *o=S.px+yy*W; float h=base-yy-.5f; __builtin_memcpy(o,S.sky,(unsigned long)W*4);
    if(edge&&h<H*.08f) for(int x=0;x<edge;x++){ o[x]=rgb(L*215+3,L*215+4,L*215+12); o[W-1-x]=rgb(R*215+3,R*215+4,R*215+12); }
    int inF=(on&FUTURE)&&yy<strip, inP=(on&(PEAKS|HARMONY))&&yy>=strip&&yy<strip*1.6f;
    if(inF) for(int x=edge;x<W-edge;x++) if(S.cf[x]>0){ float v=S.cf[x]; u32 p=o[x]; o[x]=rgb((p&255)+v*125,(p>>8&255)+v*150,(p>>16&255)+v*105); }
    if(inP) for(int x=edge;x<W-edge;x++){
      u32 p=o[x]; float r=p&255,g=p>>8&255,bl=p>>16&255;
      if((on&PEAKS)&&S.cp[x]>0){ float v=minf(S.cp[x],1)*150; r+=v; g+=v; bl+=v*.7f; }
      if((on&HARMONY)&&yy<strip+lineH){ float v=S.ct[x]*225; r=maxf(r,v); g=maxf(g,v); bl=maxf(bl,v); }
      if((on&HARMONY)&&yy<strip*1.35f&&S.cp[x]>1) r=g=bl=225;
      o[x]=rgb(r,g,bl);
    }
    if(h>tall+1) continue;
    for(int x=edge;x<W-edge;x++){
      if(h<=S.flat[x]){ o[x]=S.body[x]; continue; }
      if(S.cy[x]<h-1) continue;
      float cov=clamp((S.cy[x]-h)*S.slope[x]+.5f); if(cov<=0) continue;
      u32 p=o[x]; float r=p&255,g=p>>8&255,bl=p>>16&255,d=S.cs[x],m=maxf(0,-d),c=maxf(0,d);
      float u=clamp((h-S.ch[x])/(S.cy[x]-S.ch[x]+1.5f)); u=u*(1.6f-.6f*u);
      float R1=mix(0,0,m,c),G1=mix(0,1,m,c),B1=mix(0,2,m,c); R1+=u*(250-R1); G1+=u*(250-G1); B1+=u*(255-B1);
      o[x]=rgb(r+cov*(R1-r),g+cov*(G1-g),bl+cov*(B1-bl));
    }
  }
  /* history: newest at the top, flowing down */
  float lps=S.rate/(HOP*2.f), phase=((S.step&1)*HOP+S.fill)/(HOP*2.f); int nh=H-base;
  for(int yy=base;yy<H;yy++){
    u32 *o=S.px+yy*W; float t=(yy-base+.5f)/nh, q=t*secs*lps+phase; int l=(int)q; float w=q-l, fade=t>.7f?(1-t)/.3f:1;
    if(yy-base<lineH*.5f){ for(int x=0;x<W;x++) o[x]=(x<edge||x>=W-edge)?0xff0c0403u:rgb(ink[0][0][0],ink[0][0][1],ink[0][0][2]); continue; }
    if(!hist||l+2>(int)S.lines||l+2>LINES){ for(int x=0;x<W;x++) o[x]=0xff0c0403u; continue; }
    int i0=(int)((S.lines-1-l)%LINES), i1=(int)((S.lines-2-l+LINES)%LINES);
    u32 *A=tint(i0,on,W,edge), *B=tint(i1,on,W,edge), wb=(u32)(w*fade*256), wa=(u32)(fade*256)-wb;
    for(int x=edge;x<W-edge;x++) o[x]=0xff000000u|((((A[x]&0xff00ff)*wa+(B[x]&0xff00ff)*wb)>>8)&0xff00ff)|((((A[x]&0xff00)*wa+(B[x]&0xff00)*wb)>>8)&0xff00);
    float pl=S.pulse[i0][0]*.84f*fade*((on&PULSES)!=0), pr=S.pulse[i0][1]*.84f*fade*((on&PULSES)!=0);
    for(int x=0;x<edge;x++) o[x]=rgb(pl+3,pl+4,pl+12);
    for(int x=W-edge;x<W;x++) o[x]=rgb(pr+3,pr+4,pr+12);
  }
}
