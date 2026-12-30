#include "k.h"
extern u8 apps_bin[],apps_bin_end[];
static void install_apps(void){u8*p=apps_bin;while(p<apps_bin_end&&*p){char*n=(char*)p;p+=strlen(n)+1;u32 l;memcpy(&l,p,4);p+=4;if(!f_find(n))f_write(n,(char*)p,l,"system");p+=l;}}
void kmain(u32 magic,u32*mb){arch_init(magic,mb);proc_init();gfx_init();video_init();klog("video %dx%d",scrw,scrh);
  int loaded=fs_load();if(!loaded)install_apps();int n=brain_init();klog("model: %d weights, files: %d (%s)",n,f_count(),loaded?"from disk":"fresh");
  ui_init();agents_init();kthread("ui",ui_thread,0,2000);klog("ready in %u ms",ms_now());sched_start();}
