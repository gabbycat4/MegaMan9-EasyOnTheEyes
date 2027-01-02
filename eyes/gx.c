/* SPDX-License-Identifier: GPL-3.0-or-later
 * Which picture is next? The Wii's video chip reads that when the visible lines
 * begin; the game changes it in the blank lines before. The engine reads it at
 * the very start of the blank lines, side by side with the game: now and then it
 * was first, showed the old picture twice and left the next one out. Here the
 * engine does everything as before, only the picture waits for the visible lines. */
#include "vi/vi.h"
#include "wiillr/gx.h"
#include "wiillr/host_session.h"
#include "state.h"
static int eote_not_yet(unsigned* a,unsigned* w,unsigned* h,unsigned* s){(void)a;(void)w;(void)h;(void)s;return 0;}
/* Buttons pressed in the list of save states do not reach the game. */
static void eote_filter(const WiiIosNative* ios,WiiBluetoothInput* input) {
    wii_home_menu_mod_filter(ios,input);
    if(eote_states_hold())input->buttons=0;
}
#define wii_home_menu_mod_filter eote_filter
#define wii_gx_tick wii_gx_tick_engine
#define gcn_vi_xfb_info eote_not_yet
#include "src/gx.c"
#undef gcn_vi_xfb_info
#undef wii_gx_tick
#undef wii_home_menu_mod_filter
enum { EOTE_BLANK=729000 };                   /* processor ticks: 1 ms of the Wii's time */
static struct {u64 field,start;bool due;} eote_picture;
void* eote_library_symbol(WiiGx* g,const char* name){return wii_gx_extension(g,name);}
static bool eote_show(WiiGx* g) {
    u32 address,width,height,stride;
    if(!gcn_vi_xfb_info(&address,&width,&height,&stride))return true;
    GcnllrNativeGxMemory range;
    const u64 extent=(u64)(height-1)*stride+(u64)width*2;
    if(!width || !height || width>1024 || height>1024 || extent>0xffffffffu ||
       !resolve(g,address,(u32)extent,&range))return false;
    if(g->presentation && !g->presentation->select_source(address))return false;
    const int resident=wii_gx_output_present(g,address,width,height,stride);
    if(resident<0 || (!resident && !g->api->present(range.bytes,width,height,stride)))return false;
    g->scanout_address=address;g->scanout_width=width;g->scanout_height=height;g->scanout_stride=stride;
    return true;
}
bool wii_gx_tick(WiiGx* g) {
    if(!wii_gx_tick_engine(g))return false;
    if(!g->api || g->quit)return true;
    if(eote_picture.field!=g->scanouts) {
        eote_picture.field=g->scanouts;eote_picture.start=g->cpu->cycles;eote_picture.due=true;
    }
    if(eote_picture.due && g->cpu->cycles-eote_picture.start>=EOTE_BLANK) {
        eote_picture.due=false;
        if(!eote_show(g))return false;
    }
    return eote_states_tick(g,eote_show);
}
