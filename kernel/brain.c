// The on-device model. Two bidirectional GRU layers over hashed character n-grams (~323k weights),
// predicting one intent for the sentence and one slot tag per word. Built with SSE; nothing else is.
#include "k.h"
typedef float v4 __attribute__((vector_size(16),aligned(4)));
extern u8 brain_bin[];
const char*intent_name[I_N]={"open_app","close_app","list_files","read_file","write_file","append_file","delete_file","rename_file","search_files","list_processes","system_status","undo","remind","create_agent","remove_agent","set_sky","show_journal","help","greet","calc","time","fix_app","make_app","other","about","thanks","boost_app","slow_app"};
enum {D=48,H=64,MT=40};
typedef struct {float*ih,*hh,*bi,*bh;int in;} gru;
static float*emb,*tagw,*tagb,*intw,*intb;static gru g[4];static u32 B;static const u8*rd;
static float *q8(int n){float s=*(float*)rd;rd+=4;float*o=kmalloc(n*4);for(int i=0;i<n;i++)o[i]=(signed char)rd[i]*s;rd+=(n+3)&~3;return o;}
static float *f32(int n){float*o=kmalloc(n*4);memcpy(o,rd,n*4);rd+=n*4;return o;}
int brain_init(void){u32*h=(u32*)brain_bin;if(memcmp(h,"RKBN",4)||h[2]!=D||h[3]!=H||h[4]!=S_N||h[5]!=I_N)panic("model does not match this kernel");B=h[1];rd=brain_bin+28;emb=q8(B*D);
  for(int i=0;i<4;i++){int in=i<2?D:2*H;g[i].in=in;g[i].ih=q8(3*H*in);g[i].hh=q8(3*H*H);g[i].bi=f32(3*H);g[i].bh=f32(3*H);}
  tagw=q8(S_N*2*H);tagb=f32(S_N);intw=q8(I_N*4*H);intb=f32(I_N);return B*D+2*3*H*(D+H+2)+2*3*H*(3*H+2)+S_N*(2*H+1)+I_N*(4*H+1);}
static inline float dot(const float*a,const float*b,int n){v4 s={0,0,0,0};for(int i=0;i<n;i+=4)s+=*(const v4*)(a+i)**(const v4*)(b+i);return s[0]+s[1]+s[2]+s[3];}
static inline float ex(float x){if(x>40)x=40;if(x<-40)return 0;float t=x*1.44269504f;int k=(int)(t<0?t-.5f:t+.5f);float r=(t-k)*.69314718f;union{float f;u32 u;}v;v.u=(u32)(k+127)<<23;return v.f*(1+r*(1+r*(.5f+r*(.16666667f+r*(.04166667f+r*.00833333f)))));}
static inline float sig(float x){return 1/(1+ex(-x));}static inline float th_(float x){float e=ex(-2*x);return (1-e)/(1+e);}
static void run(const gru*q,const float*x,int sx,int n,float*out,int rev){float h[H]__attribute__((aligned(16)));memset(h,0,sizeof h);
  for(int k=0;k<n;k++){int t=rev?n-1-k:k;const float*v=x+t*sx;float r[H],z[H],m[H];
    for(int i=0;i<H;i++){r[i]=sig(dot(q->ih+i*q->in,v,q->in)+q->bi[i]+dot(q->hh+i*H,h,H)+q->bh[i]);z[i]=sig(dot(q->ih+(H+i)*q->in,v,q->in)+q->bi[H+i]+dot(q->hh+(H+i)*H,h,H)+q->bh[H+i]);
      m[i]=th_(dot(q->ih+(2*H+i)*q->in,v,q->in)+q->bi[2*H+i]+r[i]*(dot(q->hh+(2*H+i)*H,h,H)+q->bh[2*H+i]));}
    for(int i=0;i<H;i++)h[i]=(1-z[i])*m[i]+z[i]*h[i];memcpy(out+t*2*H+(rev?H:0),h,sizeof h);}}
static u32 fnv(const char*p,const char*s,int n){u32 h=2166136261u;for(;*p;p++)h=(h^(u8)*p)*16777619u;for(int i=0;i<n;i++)h=(h^(u8)s[i])*16777619u;return (h^h>>15)%B;}
static int an(int c){return (c>='0'&&c<='9')||(lower(c)>='a'&&lower(c)<='z');}
static int known(const char*w){return f_resolve(w)||find_proc(w)||!strcasecmp_(w,"files")||!strcasecmp_(w,"activity")||!strcasecmp_(w,"journal");}
void brain_think(const char*text,thought*o){u64 t0=rdtsc();memset(o,0,sizeof*o);o->intent=I_OTHER;static float x[MT*D],h1[MT*2*H],h2[MT*2*H];int a[MT],e[MT],n=0;
  for(int i=0;text[i]&&n<MT;){if((u8)text[i]<=32){i++;continue;}int j=i+1;if(an(text[i])){while(an(text[j])||text[j]=='.'||text[j]=='_'||text[j]=='\''||text[j]=='-')j++;while(j-i>1&&!an(text[j-1]))j--;}a[n]=i;e[n++]=j;i=j;}
  if(!n)return;memset(x,0,sizeof x);
  for(int k=0;k<n;k++){char w[66];int l=min(e[k]-a[k],62);w[0]='<';for(int i=0;i<l;i++)w[1+i]=lower(text[a[k]+i]);w[l+1]='>';w[l+2]=0;u32 f[24];int m=0;f[m++]=fnv("w",w+1,l);for(int i=0;i<l&&i<14;i++)f[m++]=fnv("3",w+i,3);
    int dg=0,nu=1,dt=0;for(int i=1;i<=l;i++){int c=w[i],d=c>='0'&&c<='9';dg|=d;dt|=c=='.';if(!d&&c!='.')nu=0;}if(dg)f[m++]=fnv("#d","",0);if(nu)f[m++]=fnv("#n","",0);if(dt&&l>2)f[m++]=fnv("#x","",0);
    char nm[66];strlcpy_(nm,w+1,l+1);if(l>1&&known(nm)){f[m++]=fnv("#k","",0);f[m++]=fnv("#K","",0);}
    for(int i=0;i<m;i++)for(int d=0;d<D;d++)x[k*D+d]+=emb[f[i]*D+d];for(int d=0;d<D;d++)x[k*D+d]/=m;}
  run(&g[0],x,D,n,h1,0);run(&g[1],x,D,n,h1,1);run(&g[2],h1,2*H,n,h2,0);run(&g[3],h1,2*H,n,h2,1);
  static float p[4*H];for(int i=0;i<2*H;i++){float s=0,m=-9;for(int k=0;k<n;k++){float v=h2[k*2*H+i];s+=v;if(v>m)m=v;}p[i]=s/n;p[2*H+i]=m;}
  float l[I_N],mx=-1e9f,z=0;for(int i=0;i<I_N;i++){l[i]=dot(intw+i*4*H,p,4*H)+intb[i];if(l[i]>mx)mx=l[i],o->intent=i;}for(int i=0;i<I_N;i++)z+=ex(l[i]-mx);o->conf=1/z;
  int lo[S_N],hi[S_N];for(int j=0;j<S_N;j++)lo[j]=-1;for(int k=0;k<n;k++){int bt=0;float bv=-1e9f;for(int j=0;j<S_N;j++){float v=dot(tagw+j*2*H,h2+k*2*H,2*H)+tagb[j];if(v>bv)bv=v,bt=j;}if(lo[bt]<0)lo[bt]=k;hi[bt]=k;}
  for(int j=1;j<S_N;j++)if(lo[j]>=0){int s=a[lo[j]],f=e[hi[j]];if(f-s>1&&(text[s]=='"'||text[s]=='\'')&&text[f-1]==text[s])s++,f--;strlcpy_(o->slot[j],text+s,min(f-s+1,256));}
  o->us=us_since(t0);}
int brain_pct(const thought*t){return (int)(t->conf*100);}
// ---- sums (lives here because this is the only file allowed to use floating point)
static const char*cp;static int cbad;static double cexpr(void);
static int word(const char*w){while(*cp==' ')cp++;int l=strlen(w);for(int i=0;i<l;i++)if(lower(cp[i])!=w[i])return 0;if(an(w[0])&&an(cp[l])&&!(cp[l]>='0'&&cp[l]<='9'))return 0;cp+=l;return 1;}
static double cprim(void){while(*cp==' ')cp++;if(word("("))
  {double v=cexpr();if(!word(")"))cbad=1;return v;}if(*cp=='-'){cp++;return -cprim();}if(!((*cp>='0'&&*cp<='9')||*cp=='.')){cbad=1;return 0;}double v=0,f=1;int d=0;for(;(*cp>='0'&&*cp<='9')||*cp=='.'||*cp==',';cp++){if(*cp==',')continue;if(*cp=='.'){d=1;continue;}v=v*10+*cp-'0';if(d)f*=10;}v/=f;if(word("%")){v/=100;if(word("of"))v*=cprim();}return v;}
static double cterm(void){double v=cprim();for(;;){if(word("*")||word("x")||word("times")||word("multiplied by"))v*=cprim();else if(word("/")||word("divided by")||word("over")){double q=cprim();if(q==0){cbad=2;return 0;}v/=q;}else return v;}}
static double cexpr(void){double v=cterm();for(;;){if(word("+")||word("plus"))v+=cterm();else if(word("-")||word("minus"))v-=cterm();else return v;}}
int calc(const char*s,char*o,int cap){cp=s;cbad=0;double v=cexpr();while(*cp==' '||*cp=='='||*cp=='?'||*cp=='.')cp++;if(*cp&&!cbad)cbad=1;if(cbad)return cbad==2?-1:0;int neg=v<0;if(neg)v=-v;if(v>4e9){strlcpy_(o,"a number too large for me",cap);return 1;}v+=5e-7;u32 a=(u32)v,f=(u32)((v-a)*1e6);char t[12];snprintf_(t,12,"%06u",f);int l=6;while(l&&t[l-1]=='0')l--;t[l]=0;snprintf_(o,cap,"%s%u%s%s",neg?"-":"",a,l?".":"",t);return 1;}
