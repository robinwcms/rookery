#include "k.h"

void kmain(u32 magic, u32 *mb) {
    arch_init(magic, mb);
    proc_init();
    gfx_init();
    video_init();
    klog("video %dx%d", scrw, scrh);
    int loaded = fs_load();
    int n = brain_init();
    klog("model: %d weights, files: %d (%s)", n, f_count(), loaded ? "from disk" : "fresh");
    char z[12];
    if (settings_get("zone", z, 12))
        zone_min = clampi(atoi_(z), -14 * 60, 14 * 60);
    ui_init();
    agents_init();
    kthread("ui", ui_thread, 0, 2000);
    klog("ready in %u ms", ms_now());
    sched_start();
}
