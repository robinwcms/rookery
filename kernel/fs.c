// Files live in memory; the Scribe writes snapshots to disk into two alternating slots, so a power cut loses at most the newest one.
#include "k.h"
file files[MAXF];int fs_dirty,fs_seq;u32 fs_saved_at;jent jr[NJ];int jn;
int name_ok(const char*n){int l=strlen(n);if(!l||l>46)return 0;for(;*n;n++)if(*n<33||*n>126||strchr_("<>\"|*?\\",*n))return 0;return 1;}
file *f_find(const char*n){for(int i=0;i<MAXF;i++)if(files[i].used&&!strcasecmp_(files[i].name,n))return &files[i];return 0;}
file *f_resolve(const char*n){file*f=f_find(n);if(f)return f;static const char*x[]={".txt",".md",".ql",".log"};char b[64];for(int i=0;i<4;i++){snprintf_(b,64,"%s%s",n,x[i]);if((f=f_find(b)))return f;}return 0;}
int f_count(void){int n=0;for(int i=0;i<MAXF;i++)n+=files[i].used;return n;}
int f_write(const char*n,const char*d,int len,const char*by){file*f=f_find(n);if(!f){for(int i=0;i<MAXF&&!f;i++)if(!files[i].used)f=&files[i];if(!f)return 0;memset(f,0,sizeof*f);f->used=1;strlcpy_(f->name,n,48);}
  char*c=kstrndup(d,len);if(f->data)kfree(f->data);f->data=c;f->len=len;f->mtime=now_epoch();strlcpy_(f->by,by,16);fs_dirty=1;ui_dirty();return 1;}
int f_delete(const char*n){file*f=f_find(n);if(!f)return 0;kfree(f->data);f->data=0;f->used=0;fs_dirty=1;ui_dirty();return 1;}
int f_rename(const char*a,const char*b){file*f=f_find(a);if(!f||!name_ok(b)||(f_find(b)&&f_find(b)!=f))return 0;strlcpy_(f->name,b,48);f->mtime=now_epoch();fs_dirty=1;ui_dirty();return 1;}
static int stop(const char*w){static const char*s[]={"the","a","an","my","of","in","on","to","about","for","and","is","are","was","with","file","files","note","txt","md","ql","log"};for(int i=0;i<NEL(s);i++)if(!strcmp(s[i],w))return 1;return 0;}
int f_search(const char*q,int*idx,int*sc,int cap){char w[8][32];int nw=0;for(const char*p=q;*p&&nw<8;){while(*p&&!((lower(*p)>='a'&&lower(*p)<='z')||(*p>='0'&&*p<='9')))p++;int l=0;while(*p&&((lower(*p)>='a'&&lower(*p)<='z')||(*p>='0'&&*p<='9'))){if(l<31)w[nw][l++]=lower(*p);p++;}w[nw][l]=0;if(l&&!stop(w[nw]))nw++;}
  int n=0;for(int i=0;i<MAXF;i++)if(files[i].used){int s=0;if(*q&&strcasestr_(files[i].data,q))s+=6;for(int k=0;k<nw;k++){char st[32];strlcpy_(st,w[k],32);int l=strlen(st);if(l>4&&st[l-1]=='s')st[l-1]=0;if(strcasestr_(files[i].data,st))s+=2;if(strcasestr_(files[i].name,st))s+=3;}
    int need=nw>2?2*(nw/2+1):2;if(s<need)continue;int l=strlen(files[i].name);if(l>3&&!strcmp(files[i].name+l-3,".ql"))s-=1;int j=n<cap?n++:cap-1;while(j>0&&sc[j-1]<s){idx[j]=idx[j-1];sc[j]=sc[j-1];j--;}idx[j]=i;sc[j]=s;}return n;}
// ---- snapshots
#define SLOT_SECT 4096
typedef struct {char magic[4];u32 ver,seq,len,sum,count;} hdr;
static u32 sum(const u8*p,u32 n){u32 a=1,b=0;while(n--){a=(a+*p++)%65521;b=(b+a)%65521;}return b<<16|a;}
int fs_save(void){if(!disk_present())return 0;sbuf b={0};int c=0;for(int i=0;i<MAXF;i++)if(files[i].used){file*f=&files[i];sb_add(&b,f->name,48);sb_add(&b,f->by,16);sb_add(&b,(char*)&f->mtime,4);sb_add(&b,(char*)&f->len,4);sb_add(&b,f->data,f->len);while(b.len&3)sb_add(&b,"\0",1);c++;}
  fs_dirty=0;if(b.len>(SLOT_SECT-1)*512){kfree(b.s);return 0;}int s=fs_seq+1;u8 h[512];memset(h,0,512);hdr*H=(hdr*)h;memcpy(H->magic,"RKFS",4);H->ver=1;H->seq=s;H->len=b.len;H->count=c;H->sum=b.len?sum((u8*)b.s,b.len):1;
  int ns=(b.len+511)/512;char*p=kmalloc(ns*512+512);memcpy(p,b.s,b.len);kfree(b.s);u32 base=8+(s&1)*SLOT_SECT;int ok=(!ns||disk_rw(base+1,p,ns,1))&&disk_rw(base,h,1,1);kfree(p);if(ok){fs_seq=s;fs_saved_at=now_epoch();}else fs_dirty=1;return ok;}
int fs_load(void){if(!disk_present())return 0;u8 h[2][512];u32 q[2]={0,0};for(int k=0;k<2;k++){hdr*H=(hdr*)h[k];if(disk_rw(8+k*SLOT_SECT,h[k],1,0)&&!memcmp(H->magic,"RKFS",4)&&H->len<=(SLOT_SECT-1)*512)q[k]=H->seq;}
  for(int t=0;t<2;t++){int k=q[1]>q[0];if(!q[k])return 0;hdr*H=(hdr*)h[k];int ns=(H->len+511)/512;char*p=kmalloc(ns*512+512);if((!ns||disk_rw(9+k*SLOT_SECT,p,ns,0))&&(H->len?sum((u8*)p,H->len):1)==H->sum){u32 o=0;for(u32 i=0;i<H->count&&i<MAXF;i++){file*f=&files[i];memset(f,0,sizeof*f);memcpy(f->name,p+o,48);memcpy(f->by,p+o+48,16);f->name[47]=f->by[15]=0;memcpy(&f->mtime,p+o+64,4);memcpy(&f->len,p+o+68,4);o+=72;f->data=kstrndup(p+o,f->len);f->used=1;o=(o+f->len+3)&~3u;}
      fs_seq=q[k];fs_saved_at=now_epoch();kfree(p);return 1;}kfree(p);q[k]=0;}return 0;}
// ---- journal: every agent action, with what is needed to reverse it
jent *j_add(const char*who,const char*tool,const char*arg){jent*j=&jr[jn++%NJ];if(j->data)kfree(j->data);memset(j,0,sizeof*j);j->when=now_epoch();strlcpy_(j->who,who,16);strlcpy_(j->tool,tool,20);strlcpy_(j->arg,arg,64);for(char*p=j->arg;*p;p++)if(*p=='\n')*p=' ';return j;}
jent *j_at(int back){return back<jn&&back<NJ?&jr[(jn-1-back)%NJ]:0;}
int j_undo(char*m,int cap){for(int b=0;;b++){jent*j=j_at(b);if(!j)break;if(!j->undo||j->status!=J_OK)continue;int ok=0;
    if(j->undo==1){ok=f_write(j->name,j->data,j->len,j->by);snprintf_(m,cap,"Put %s back the way it was before %s's %s.",j->name,j->who,j->tool);}
    else if(j->undo==2){ok=f_delete(j->name);snprintf_(m,cap,"Removed %s, which %s had just created.",j->name,j->who);}
    else if(j->undo==3){ok=f_rename(j->name,j->old);snprintf_(m,cap,"Renamed %s back to %s.",j->name,j->old);}
    j->status=ok?J_UNDONE:J_OK;if(!ok)snprintf_(m,cap,"I could not undo %s on %s.",j->tool,j->name);return ok;}
  strlcpy_(m,"There is nothing left to undo.",cap);return 0;}
