// SPDX-License-Identifier: GPL-3.0-or-later
// Easy on the Eyes. Included at the end of native/mm9_compositor.cpp, whose
// readers it shares. The same order, clipping and colors as compose(), but every
// layer and sprite piece stays a picture of its own with its true place.
#include "scene.h"
#include <cmath>
#include <unordered_map>
namespace {
constexpr int eote_pad=16;              // spare pixels round a layer
constexpr uint32_t eote_stars=0x803150b4; // the boss introduction: places of its 32 rows of stars, 1/256 pixel
constexpr uint32_t eote_center=0x80304dec;// the middle of the camera, x and y: a shake never moves it
constexpr uint32_t eote_hero=0x80313ed8;  // Mega Man himself: his drawing part, 0x40 into the object
struct EoteMark {uint32_t begin,end,object,table;int32_t x,y,camera_x,camera_y;bool hud;unsigned margin0,margin1;};
struct EotePast {uint64_t step;int32_t x,y;uint32_t table;};
struct EoteLayerPast {bool valid{},stars{};unsigned rest_u{},rest_v{};int back_x{},back_y{};
    unsigned at{};std::array<std::array<int32_t,224>,8> trail{};std::array<int32_t,224> behind{};std::array<uint16_t,32> star{};uint32_t map{},tiles{};unsigned mode{};std::array<uint16_t,224> u{},v{};};
struct EoteState {
    std::vector<EoteMark> marks;
    std::unordered_map<uint32_t,EotePast> past;
    std::array<EoteLayerPast,4> layers;
    uint64_t step{};uint32_t scene{~0u};
    bool camera{};int32_t camera_x{},camera_y{};
    bool follow{};int32_t whole_x{};
    bool slide{},edges{},door{};int trim{};int ground_y{},ground_x{};
    // The gentle camera: the mean of its last places. It never looks where the real one was not.
    std::array<int32_t,8> trail{};unsigned trail_at{};int64_t shown{};bool trailing{};
    bool settled{},shaking{};int shake_x{},shake_y{};float jolt_x{},jolt_y{};uint64_t shakes{};   // how far a shake has thrown the picture
    float still{};unsigned calm{};uint64_t eased{};int32_t most{};
    std::vector<uint32_t> atlas=std::vector<uint32_t>(EOTE_ATLAS_WIDTH*EOTE_ATLAS_ROWS);
    std::vector<EoteQuad> quads;
    uint32_t sky{};                        // the background color the game asked for
    EoteScene out{};
    unsigned shelf_x{},shelf_y{},shelf_h{};
    uint64_t checked{},wrong{},worst{},cuts{},unmatched{},mismatch_camera{},followed{},stars{},slides{},doors{};
} eote;
bool eote_place(unsigned w,unsigned h,unsigned& u,unsigned& v) {
    if(eote.shelf_x+w>EOTE_ATLAS_WIDTH){eote.shelf_x=0;eote.shelf_y+=eote.shelf_h;eote.shelf_h=0;}
    if(eote.shelf_y+h>EOTE_ATLAS_ROWS)return false;
    u=eote.shelf_x;v=eote.shelf_y;eote.shelf_x+=w;eote.shelf_h=std::max(eote.shelf_h,h);return true;
}
uint32_t eote_rgba(uint16_t c) {
    const unsigned r=c>>11,g=(c>>5)&63,b=c&31;
    return ((r<<3)|(r>>2))|(((g<<2)|(g>>4))<<8)|(((b<<3)|(b>>2))<<16)|0xff000000u;
}
int eote_wrap(unsigned now,unsigned before,unsigned size) {
    int d=int((now-before)&(size-1));return d>=int(size/2)?d-int(size):d;
}
bool eote_shake=false;                       // false: crashes do not shake the picture
unsigned eote_steps=8;                       // 1 as the game, 4 soft, 8 gentle: the walk's rhythm is 8 steps long
bool eote_build(const Reader& r,unsigned width,const WiiMm9MarginSprite* margins,unsigned margin_count,
                const WiiMm9SpriteAnchor* anchors,unsigned anchor_count) {
    ++eote.step;eote.quads.clear();eote.shelf_x=eote.shelf_y=eote.shelf_h=0;
    const int left=int(width-256)/2;
    const auto scene=r.u16(0x803140c0);
    const bool centered=scene==0x0000 || scene==0x0101,finite=scene==0x0202;
    bool cut=uint32_t(scene)!=eote.scene;eote.scene=scene;
    // The camera the game drew its figures with, in 1/256 pixel.
    bool camera=false;int32_t cx=0,cy=0;
    for(const auto& m:eote.marks)if(!m.hud){cx=m.camera_x;cy=m.camera_y;camera=true;break;}
    NativePalette background{r,0},sprites{r,1};
    const auto config=r.u32(world+0x40),flags=r.u32(world),enabled=r.u32(config)>>8;
    const auto graphics=r.u32(resources+0x258);
    std::array<Layer,4> layers{};
    for(unsigned order=0;order<4;++order) {
        const auto id=r.u32(0x80281e48+order*4);need(id<=63,"Unbound MM9 background id");
        auto& layer=layers[order];layer.slot=id>>4;
        if(!(enabled&(id&15)))continue;
        const auto a=r.u16(config+8+layer.slot*2);layer.width=256u<<((a>>14)&1);layer.height=256u<<((a>>15)&1);layer.priority=a&3;
        layer.map=graphics+((flags>>11)&0x70000)+((a<<3)&0xf800);layer.tiles=graphics+((flags>>8)&0x70000)+((a<<12)&0x3c000);
        layer.u=r.u16(config+0x10+layer.slot*4);layer.v=r.u16(config+0x12+layer.slot*4);
        layer.mode=r.u8(backgrounds+0x90+order);layer.scroll=r.u32(backgrounds+0x94+order*4);
        layer.map_data=r.bytes(layer.map,(layer.width/8)*(layer.height/8)*2);layer.tile_data=r.bytes(layer.tiles,256*256/2);
        if(!centered && !finite)world_source(r,id,layer);
    }
    const auto room=room_view(r,layers);
    // The picture's own ground decides which camera counts.
    bool ground=false;int gx=0,gy=0;
    for(const auto& l:layers)if(l.world_grid){ground=true;gx=l.world_x;gy=l.world_y;break;}
    if(!camera && ground){cx=gx*256;cy=gy*256;camera=true;}
    if(camera && ground && (std::abs((cx>>8)-gx)>1 || std::abs((cy>>8)-gy)>1)){++eote.mismatch_camera;cx=gx*256;cy=gy*256;}
    // A crash throws the picture about for a while, up to 8 pixels. The middle of the
    // camera stays calm. Only when both were together before: rooms and doors are apart for other reasons.
    eote.shake_x=eote.shake_y=0;
    if(camera && ground) {
        const int ax=gx-((int32_t(r.u32(eote_center))>>8)-128),ay=gy-((int32_t(r.u32(eote_center+4))>>8)-112);
        const bool together=!ax && !ay,thrown=!together && (cut || eote.settled || eote.shaking) && std::abs(ax)<=12 && std::abs(ay)<=12;
        eote.shaking=thrown;eote.settled=together;
        if(thrown){eote.shake_x=ax;eote.shake_y=ay;cx=(gx-ax)*256;cy=(gy-ay)*256;++eote.shakes;}
    } else eote.settled=eote.shaking=false;
    const bool thrown=eote.shake_x || eote.shake_y;
    // The game puts the camera 128 pixels left of Mega Man and drops the rest of
    // the pixel: 1 1 2 1 1 2 instead of 1.375 every step. While it follows him,
    // give that rest back. At the last column of a room it has to stay whole.
    const int32_t whole=cx;bool follow=false;
    if(camera && ground && !(cx&255)) {
        const auto place=r.u32(eote_hero+0xc);
        if(place==eote_hero+0x20) {
            const auto hero=int32_t(r.u32(place));
            follow=(hero>>8)-(cx>>8)==128 && !(room.active && int(room.maximum-room.origin)<=256) &&
                (eote.follow || std::abs(int64_t(whole)-eote.whole_x)<=512);
            if(follow){cx+=hero&255;++eote.followed;}
        }
    }
    eote.follow=follow;eote.whole_x=whole;
    // From room to room, up or down, the picture takes 64 steps for 224 rows:
    // 3.5 each, shown as 4 3 4 3. Every second step has lost half a pixel.
    const auto row224=[](int y){return ((y%224)+224)%224;};
    const int moved=std::abs(gy-eote.ground_y),at=row224(gy);
    const bool slide=ground && !cut && eote.settled && (cy&255)==0 && (cy>>8)==gy && (moved==3 || moved==4) &&
        (at%7==0 || at%7==3) && (row224(eote.ground_y)%7==0 || row224(eote.ground_y)%7==3) && (at%7)!=(row224(eote.ground_y)%7);
    if(slide){++eote.slides;if(at%7==3)cy+=128;}
    eote.slide=slide;eote.ground_y=gy;
    // A picture without figures has no camera. For its layers that is no new scene.
    const bool layers_cut=cut || (camera && eote.camera &&
        (std::abs(int64_t(cx)-eote.camera_x)>eote_pad*256 || std::abs(int64_t(cy)-eote.camera_y)>eote_pad*256));
    if(!camera || !eote.camera || std::abs(int64_t(cx)-eote.camera_x)>eote_pad*256 || std::abs(int64_t(cy)-eote.camera_y)>eote_pad*256) {
        if(camera && eote.camera)++eote.cuts;
        cut=true;
    }
    const int32_t px=cut?cx:eote.camera_x,py=cut?cy:eote.camera_y;
    eote.camera=camera;eote.camera_x=cx;eote.camera_y=cy;
    const int base_x=ground?gx:cx>>8,base_y=ground?gy:cy>>8;
    auto& out=eote.out;out={};out.serial=uint32_t(eote.step);out.width=width;out.height=240;
    out.camera_x=float(cx-base_x*256)/256.f;out.camera_y=float(cy-base_y*256)/256.f;
    out.base_x=base_x;out.base_y=base_y;
    out.camera_dx=float(px-cx)/256.f;out.camera_dy=float(py-cy)/256.f;
    if(centered){out.clip0=float(left);out.clip1=float(left+256);}
    else if(room.active){out.clip0=float(left+int64_t(room.minimum-room.origin));out.clip1=float(left+int64_t(room.maximum-room.origin));out.clip_moves=1;
        // The original 256 columns are always shown (RoomView::visible).
        if(out.clip0>float(left)){out.clip0=float(left);out.clip_moves=0;}
        if(out.clip1<float(left+256)){out.clip1=float(left+256);out.clip_moves=0;}}
    else{out.clip0=0;out.clip1=float(width);}
    // While rooms slide, two are in the picture. Each keeps its own width; the
    // original takes the width of one for both, and changes it half way.
    int below=0;eote.edges=false;eote.trim=0;
    const auto edges=[&](const Layer& l,int x,int y,float& c0,float& c1) {
        const auto one=camera_room(r,l.world_layout,l.world_width,l.world_height,x,y);
        c0=std::min(float(left+int64_t(one.minimum-one.origin)),float(left));
        c1=std::max(float(left+int64_t(one.maximum-one.origin)),float(left+256));
    };
    if(slide && at && room.active)for(const auto& l:layers)if(l.world_grid) {
        edges(l,gx,gy-at,out.clip0,out.clip1);edges(l,gx,gy-at+224,out.below0,out.below1);
        out.clip_moves=out.below_moves=0;eote.edges=true;
        below=8+224-at;out.below=float(below);break;
    }
    // Through a boss door the picture goes 4 a step, sideways. The strips beside
    // the original picture close and open slowly on the way.
    const int column=((gx%256)+256)%256;
    const bool door=ground && !cut && !follow && column && std::abs(gx-eote.ground_x)==4 && !at && room.active;
    if(door)for(const auto& l:layers)if(l.world_grid) {
        const auto here=camera_room(r,l.world_layout,l.world_width,l.world_height,gx-column,gy);
        if(here.maximum!=gx-column+256)break;          // one wide room, no door
        float a0,a1,b0,b1;edges(l,gx-column,gy,a0,a1);edges(l,gx-column+256,gy,b0,b1);
        const auto inside=[&](float v){return std::clamp(v,0.f,float(width));};
        const float t=float(column)/256.f;
        out.clip0=inside(a0)+t*(inside(b0)-inside(a0));out.clip1=inside(a1)+t*(inside(b1)-inside(a1));
        out.clip_moves=0;eote.edges=true;++eote.doors;break;
    }
    const bool through=door || (eote.door && ground && !cut && std::abs(gx-eote.ground_x)==4);eote.door=door;   // its last step too
    eote.ground_x=gx;
    // Turning, starting and stopping take a moment. Places in 1/2048 pixel.
    {
        const int64_t before=eote.trailing?eote.shown:int64_t(cx)*8;int64_t now=int64_t(cx)*8;
        const bool stage=camera && ground && !centered && !finite;
        if(!stage || cut || !eote.trailing){eote.trail.fill(cx);eote.trailing=stage;}
        else {
            // A door or a ladder room moves the picture by itself: the trail goes along.
            const int32_t last=eote.trail[eote.trail_at];
            if(slide || through)for(auto& t:eote.trail)t+=cx-last;
            eote.trail_at=(eote.trail_at+1)&7;eote.trail[eote.trail_at]=cx;
            int64_t sum=0;for(unsigned n=0;n<eote_steps;++n)sum+=eote.trail[(eote.trail_at-n)&7];
            now=std::clamp<int64_t>(sum*(8/eote_steps),int64_t(cx-12*256)*8,int64_t(cx+12*256)*8);
            if(now!=int64_t(cx)*8){++eote.eased;eote.most=std::max(eote.most,int32_t(std::abs(now-int64_t(cx)*8)/8));}
        }
        const bool fresh=!stage || cut;
        out.camera_x+=float(now-int64_t(cx)*8)/2048.f;out.camera_dx=fresh?0.f:float(before-now)/2048.f;eote.shown=now;
        // Still: only after the camera has rested for a moment, and then slowly, so short
        // steps do not pulse. Creeping changes nothing.
        const float speed=std::max(std::fabs(out.camera_dx),std::fabs(out.camera_dy));
        eote.calm=speed<0.3f?std::min(eote.calm+1,1000u):0;
        float aim=!stage?0.f:eote.calm?1.f:std::max(0.f,1.f-speed);
        if(stage && ((aim>eote.still && eote.calm<=8) || (aim<eote.still && speed<0.5f)))aim=eote.still;
        out.still_before=fresh?(stage?1.f:0.f):eote.still;
        eote.still=fresh?out.still_before:eote.still+std::clamp(aim-eote.still,-1.f/10,1.f/20);
        if(fresh)eote.calm=1000;
        out.still=eote.still;
        // The original shake is put on top of the gentle camera, not mixed into it.
        const float jx=eote_shake?float(eote.shake_x):0.f,jy=eote_shake?float(eote.shake_y):0.f;
        out.camera_x+=jx;out.camera_y+=jy;if(!fresh){out.camera_dx+=eote.jolt_x-jx;out.camera_dy+=eote.jolt_y-jy;}
        eote.jolt_x=jx;eote.jolt_y=jy;
    }
    const auto clear=r.u16(0x8038b2f8+0x26bc);out.backdrop=eote.sky=eote_rgba(rgb565(clear&0x7fff));
    // Choosing a boss flashes the whole background white and black, 7 steps each.
    // Calm: it stays black. EOTE_FLASH=1 gives the original.
    static const bool flash=std::getenv("EOTE_FLASH") && *std::getenv("EOTE_FLASH")=='1';
    if(finite && !flash && out.backdrop==0xffffffffu)out.backdrop=0xff000000u;
    const auto add_layer=[&](unsigned order)->bool {
        const auto& l=layers[order];auto& past=eote.layers[order];
        const bool known=!layers_cut && past.valid && past.map==l.map && past.tiles==l.tiles && past.mode==l.mode;
        std::array<uint16_t,224> us{},vs{};
        for(unsigned y=0;y<224;++y) {
            auto u=l.u,v=l.v;
            if(l.mode==1)u=r.u16(l.scroll+y*2);else if(l.mode==2)v=r.u16(l.scroll+y*2);
            else if(l.mode==3){const auto s=r.u32(l.scroll+y*4);u=s&65535;v=s>>16;}
            us[y]=uint16_t(u);vs[y]=uint16_t(v);
        }
        // A farther layer thrown about in the same way is put back too.
        int back_x=0,back_y=0;
        if(!l.mode) {
            if(!thrown){past.rest_u=l.u;past.rest_v=l.v;}
            else if(eote_wrap(l.u,past.rest_u,l.width)==eote.shake_x && eote_wrap(l.v,past.rest_v,l.height)==eote.shake_y){back_x=eote.shake_x;back_y=eote.shake_y;}
        }
        static FILE* const rows=std::getenv("EOTE_ROWS")?std::fopen(std::getenv("EOTE_ROWS"),"w"):nullptr;
        if(rows){std::fprintf(rows,"%llu %04x layer %u mode %d u %d v %d size %u %u scroll %08x:",(unsigned long long)eote.step,eote.scene,order,int(l.mode),int(l.u),int(l.v),l.width,l.height,l.scroll);
            if(l.mode)for(unsigned y=0;y<224;++y)std::fprintf(rows," %d",l.mode==2?vs[y]:us[y]);std::fputc('\n',rows);}
        // Stars: 16 rows above and 16 below, 3 lines each, every row with its own
        // speed. The lines get whole pixels; the true places stand in a list.
        std::array<uint16_t,32> star{};bool stars=(eote.scene==0x0401 || eote.scene==0x0601) && l.mode==3 && l.width==256;
        const auto star_line=[](unsigned n){return (n<16?16u:160u-48u)+n*3;};
        const auto star_row=[](unsigned y)->int{return y>=16 && y<64?int(y-16)/3:y>=160 && y<208?int(y-160)/3+16:-1;};
        for(unsigned n=0;stars && n<32;++n) {
            star[n]=r.u16(eote_stars+n*2);
            for(unsigned y=star_line(n);y<star_line(n)+3;++y)if((us[y]&255)!=(star[n]>>8))stars=false;
        }
        if(stars)++eote.stars;
        const bool stars_known=known && stars && past.stars;
        const bool lines=l.mode!=0;const int pad_y=lines?0:eote_pad;
        // Story and "new weapon" screens are 256 wide, and the strips beside them begin
        // the same row again: a wall goes on that way, but a line of text or a lone
        // figure stood there twice. Cut the screen into blocks between empty rows. A
        // block whose two ends are plain is complete: beside it its ends go on.
        std::array<bool,28> alone{},lone{};std::array<int,28> over{};
        if(!ground && !centered && !finite && l.width==256 && !l.world_grid) {
            enum:uint8_t {EMPTY,PLAIN,OPEN};std::array<uint8_t,28> kind{};std::array<bool,28> sloped{};constexpr int most_over=16;
            for(unsigned n=0;n<28;++n) {
                bool straight=true;
                for(unsigned y=n*8;lines && y<n*8+8;++y)straight&=!(us[y]&255);
                if(!lines)straight&=!(l.u&7) && (!(l.u&255) || !known || past.u[0]==l.u);  // a box may stand aside, not move
                // Stars pass through their start now and then. They are never text.
                if(l.mode && (eote.scene==0x0401 || eote.scene==0x0601) && ((n>=2 && n<8) || (n>=20 && n<26)))straight=false;
                if(!straight){kind[n]=OPEN;sloped[n]=true;continue;}
                // 0..15: a tile line of one color; 16: more than one.
                const auto line=[&](unsigned column,unsigned y)->unsigned {
                    const unsigned v=((lines?vs[n*8+y]:l.v)+n*8+y)&(l.height-1),map=(v/256)*1024+((v%256)/8)*32;
                    y=v&7;
                    const auto item=half(l.map_data,(map+((column+(lines?0:l.u/8))&31))*2);
                    const auto* d=l.tile_data+((item>>11)*32+((item>>6)&31))*32+((item&16)?7-y:y)*4;
                    for(unsigned x=1;x<4;++x)if(d[x]!=d[0])return 0x1000;
                    return (d[0]>>4)!=(d[0]&15)?0x1000u:(d[0]&15)?unsigned(item&15)*16+(d[0]&15):0u;
                };
                bool plain=true,empty=true;
                for(unsigned y=0;y<8;++y) {
                    const auto first=line(0,y),last=line(31,y);plain&=first!=0x1000 && last!=0x1000;
                    for(unsigned c=0;empty && c<32;++c)empty=line(c,y)==first && first!=0x1000;
                }
                kind[n]=!plain?OPEN:empty?EMPTY:PLAIN;
            }
            for(unsigned n=0;n<28;) {
                if(kind[n]==EMPTY){++n;continue;}
                unsigned end=n;bool whole=true;for(;end<28 && kind[end]!=EMPTY;++end)whole&=kind[end]==PLAIN;
                // Lone figures: one end is empty, so nothing goes on there. One that reaches
                // a few pixels over the edge has them at the other end of the row: put
                // them back beside it, and nothing else.
                int beyond=0;bool figure=false;bool straight=!whole;for(unsigned m=n;m<end;++m)straight&=!sloped[m];
                if(straight) {
                    const auto blank=[&](unsigned x) {
                        x=(x+(lines?0u:unsigned(l.u)))&255;
                        for(unsigned y=n*8;y<end*8;++y) {
                            const unsigned v=((lines?vs[y]:l.v)+y)&(l.height-1);
                            const auto item=half(l.map_data,((v/256)*1024+((v%256)/8)*32+x/8)*2);
                            const unsigned c=(item&32)?7-(x&7):x&7,b=(l.tile_data+((item>>11)*32+((item>>6)&31))*32+((item&16)?7-(v&7):(v&7))*4)[c/2];
                            if((c&1)?b&15:b>>4)return false;
                        }
                        return true;
                    };
                    constexpr unsigned most=most_over;unsigned a=0,b=0;
                    while(a<=most && !blank(a))++a;
                    while(b<=most && !blank(255-b))++b;
                    figure=a<=most || b<=most;if(b>most && figure)beyond=int(a);else if(a>most && figure)beyond=-int(b);
                }
                for(;n<end;++n){if(whole)alone[n]=eote.edges=true;if(figure){lone[n]=eote.edges=true;over[n]=beyond;if(beyond)eote.trim=most_over;}}
            }
        }
        // Menus: two pages side by side, and the strips showed pieces of the other one.
        // Each page gets the whole width, its one-colored wall going on beside it; sliding
        // from page to page then goes the whole width in the same time.
        bool pages=!ground && !centered && !finite && l.width==512 && !l.world_grid && !lines && !(l.v&7);
        unsigned wall=0;                       // palette * 16 + color; a box may touch the edge with its outline, color 0
        for(unsigned n=0;pages && n<28;++n)for(unsigned y=0;pages && y<8;++y) {
            const unsigned v=(l.v+n*8+y)&(l.height-1);
            for(const unsigned x:{0u,255u,256u,511u}) {
                const auto item=half(l.map_data,((v/256)*2048+(x/256)*1024+((v%256)/8)*32+(x%256)/8)*2);
                const unsigned c=(item&32)?7-(x&7):x&7,d=(l.tile_data+((item>>11)*32+((item>>6)&31))*32+((item&16)?7-y:y)*4)[c/2];
                const unsigned i=(c&1)?d&15:d>>4,one=i?unsigned(item&15)*16+i:0;
                if(!n && !y && !x)wall=one;
                pages&=wall && (one==wall || (n && !one));
            }
        }
        const unsigned page_at=pages?(l.u&511)*width:0;         // in 1/256 pixel
        if(pages){eote.edges=true;if(l.u&255)eote.trim=128;}
        const unsigned w=width+2*eote_pad,h=224+2*pad_y;unsigned au,av;
        if(!eote_place(w,h,au,av))return false;
        bool any=false;
        for(int y=-pad_y;y<224+pad_y;++y) {
            auto* row=eote.atlas.data()+size_t(av+unsigned(y+pad_y))*EOTE_ATLAS_WIDTH+au;
            std::fill(row,row+w,0u);
            const unsigned u=lines?us[unsigned(y)]:l.u,v=((lines?vs[unsigned(y)]:l.v)+unsigned(y))&(l.height-1);
            const bool shut=finite || (y>=0 && y<224 && alone[unsigned(y)/8]);
            const bool single=y>=0 && y<224 && lone[unsigned(y)/8];const int reach=single?over[unsigned(y)/8]:0;
            const auto hidden=[&](int c){return c<reach || c>=256+reach;};
            for(int x=-eote_pad;x<int(width)+eote_pad;) {
                const int column=shut?std::clamp(x-left,0,255):x-left;
                unsigned sx=(u+unsigned(column))&(l.width-1),sy=v;uint16_t item;
                if(pages) {
                    const unsigned at=(page_at/256+unsigned(x+2*int(width)))%(2*width);
                    const int in=int(at%width)-left;
                    if(in<0 || in>=256){row[x+eote_pad]=eote_rgba(background.table(wall/16)[wall&15]);any=true;++x;continue;}
                    sx=(at/width)*256+unsigned(in);
                }
                const bool inside=column>=0 && column<256 && y>=0 && y<224;
                if(l.world_grid && !inside) {
                    const int wx=l.world_x+column,wy=l.world_y+y;
                    if(wx<0 || wy<0 || unsigned(wx)>=l.world_width || unsigned(wy)>=l.world_height){++x;continue;}
                    const auto cell=half(l.world_grid_data,((unsigned(wy)/16)*l.world_stride+unsigned(wx)/16)*2);
                    if(cell>=l.world_count){++x;continue;}
                    item=half(l.world_definition_data,cell*8+((unsigned(wy)/8)&1)*4+((unsigned(wx)/8)&1)*2);sx=unsigned(wx);sy=unsigned(wy);
                } else {
                    const unsigned tile=((v/256)*(l.width/256)+sx/256)*1024+((v%256)/8)*32+(sx%256)/8;item=half(l.map_data,tile*2);
                }
                const bool edge=shut && (x<left || x>=left+256);
                int stop=x<left?left:x<left+256?left+256:int(width)+eote_pad;
                const int span=pages?1:std::min(stop-x,edge?stop-x:int(8u-(sx&7)));
                const unsigned tx=(item>>6)&31,ty=item>>11,row_in=(item&16)?7-(sy&7):(sy&7);
                const auto* pixels=l.tile_data+(ty*32+tx)*32+row_in*4;const uint16_t* colors=nullptr;
                for(int n=0;n<span;++n) {
                    const unsigned c=(sx&7)+(edge?0u:unsigned(n)),p=(item&32)?7-c:c,b=pixels[p/2],i=(p&1)?b&15:b>>4;
                    if(!i || (single && hidden(column+n)))continue;
                    if(!colors)colors=background.table(item&15);
                    row[x+eote_pad+n]=eote_rgba(colors[i]);any=true;
                }
                x+=span;
            }
        }
        const auto quad=[&](unsigned first,unsigned count,float x,float y,float dx,float dy,uint8_t kind) {
            EoteQuad q{};uint8_t clip=1;
            const int row=8+int(first)-pad_y;
            if(below && row<below && row+int(count)>below) {      // one piece for each room
                const unsigned upper=unsigned(below-row);
                q.x=x;q.y=y;q.dx=dx;q.dy=dy;q.ix=int16_t(-eote_pad);q.iy=int16_t(row);q.u=uint16_t(au);q.v=uint16_t(av+first);
                q.w=uint16_t(w);q.h=uint16_t(upper);q.kind=kind;q.clip=1;eote.quads.push_back(q);
                first+=upper;count-=upper;y+=float(upper);clip=2;
            } else if(below && row>=below)clip=2;
            q.x=x;q.y=y;q.dx=dx;q.dy=dy;q.ix=int16_t(-eote_pad);q.iy=int16_t(8+int(first)-pad_y);
            q.u=uint16_t(au);q.v=uint16_t(av+first);q.w=uint16_t(w);q.h=uint16_t(count);q.kind=kind;q.clip=clip;eote.quads.push_back(q);
        };
        // Farther layers get the gentle camera too, line by line: how far the shown
        // place is behind, and the way in this step, both in 1/2048 pixel.
        std::array<int32_t,224> behind{},way_shown{};
        if(ground && !finite && !centered) {
            const auto last=past.at;past.at=(past.at+1)&7;
            for(unsigned n=0;n<224;++n) {
                const int d=known?eote_wrap(us[n],past.u[n],l.width)-back_x+past.back_x:1000;
                if(std::abs(d)>eote_pad){for(auto& t:past.trail)t[n]=0;past.behind[n]=0;continue;}
                const int32_t here=past.trail[last][n]+d*256;
                if(slide || through)for(auto& t:past.trail)t[n]+=d*256;
                past.trail[past.at][n]=here;
                int64_t sum=0;for(unsigned k=0;k<eote_steps;++k)sum+=past.trail[(past.at-k)&7][n];
                behind[n]=int32_t(std::clamp<int64_t>(sum*(8/eote_steps)-int64_t(here)*8,-12*2048,12*2048));
                way_shown[n]=d*2048+behind[n]-past.behind[n];past.behind[n]=behind[n];
            }
        }
        if(any) {
            const float x0=float(-eote_pad);
            if(!lines) {
                const float y0=float(8-pad_y);
                if(l.world_grid && ground && l.world_x==gx && l.world_y==gy)quad(0,h,x0,y0,0,0,EOTE_WORLD);
                else {
                    int dx=known?eote_wrap(l.u,past.u[0],l.width):0,dy=known?eote_wrap(l.v,past.v[0],l.height)-back_y+past.back_y:0;
                    if(std::abs(dx)>eote_pad || std::abs(dy)>eote_pad || finite)dx=dy=0;
                    // The pages' even way, and the part of a pixel it was cut off by.
                    const float wide=pages?float(width)/256.f:1.f;
                    quad(0,h,x0-float(page_at&255)/256.f-float(behind[0])/2048.f+float(eote_shake?0:back_x),y0+float(eote_shake?0:back_y),
                        ground?float(way_shown[0])/2048.f+float(eote_shake?back_x-past.back_x:0):float(dx)*wide,float(dy+(eote_shake?back_y-past.back_y:0)),EOTE_FIXED);
                }
            } else for(unsigned y=0;y<224;) {
                // The way of a line in this step, and the part of a pixel it was cut off by, in 1/256.
                const auto way=[&](unsigned n)->std::array<int,2> {
                    if(ground && !finite && !centered)return {way_shown[n],behind[n]};
                    const int row=stars?star_row(n):-1;
                    if(row>=0){const int d=stars_known?int16_t(star[unsigned(row)]-past.star[unsigned(row)]):0;
                        return {std::abs(d)>eote_pad*256?0:d,star[unsigned(row)]&255};}
                    int d=known?eote_wrap(us[n],past.u[n],l.width):0;
                    // The shine in the blue band changes to its next drawing, 64 pixels on, while it moves.
                    if(std::abs(d)>eote_pad && eote.scene==0x0401){d=eote_wrap(unsigned(d),0,64);if(std::abs(d)>2)d=0;}
                    return {std::abs(d)>eote_pad || finite?0:d*256,0};
                };
                unsigned end=y+1;const auto d=way(y);while(end<224 && way(end)==d)++end;
                const float unit=ground && !finite && !centered?2048.f:256.f;
                quad(y,end-y,x0-float(d[1])/unit,float(8+y),float(d[0])/unit,0,EOTE_FIXED);y=end;
            }
        }
        past.valid=true;past.map=l.map;past.tiles=l.tiles;past.mode=l.mode;past.stars=stars;past.star=star;past.u=us;past.v=vs;past.back_x=back_x;past.back_y=back_y;return true;
    };
    // Sprite pieces in the order of the queue, each with the mark it came from.
    struct Piece {Sprite s;const EoteMark* mark;};
    std::vector<Piece> pieces;
    const auto begin=r.u32(sprite_pool+0x80c),end=r.u32(sprite_pool+0x808),tiles=r.u32(resources+0x25c);
    unsigned next=0,anchor=0;size_t mark=0;
    const auto insert=[&](uint32_t at) {
        while(next<margin_count && margins[next].before<=at) {
            const unsigned index=next;const auto& in=margins[next++];
            if(in.before<begin || in.x>=int(width)-left+eote_pad || in.x+int(in.width)<=-left-eote_pad || in.y>=224 || in.y+int(in.height)<=0)continue;
            Sprite s{};s.tiles=tiles+in.tile*32;s.width=in.width;s.height=in.height;s.palette=in.palette;s.priority=in.priority;s.x=in.x;s.y=in.y;
            s.flip_x=in.flags&1;s.flip_y=in.flags&2;s.limited=in.flags&4;s.margin=true;s.tile_data=r.bytes(s.tiles,s.width*s.height/2);
            const EoteMark* owner=nullptr;for(const auto& m:eote.marks)if(index>=m.margin0 && index<m.margin1){owner=&m;break;}
            pieces.push_back({s,owner});
        }
    };
    for(auto at=begin;at<end;at+=8) {
        insert(at);const auto d=r.u32(at),p=r.u32(at+4);
        Sprite s{};s.width=1u<<(((d>>2)&7)+3);s.height=1u<<(((d>>5)&7)+3);s.tiles=tiles+(d>>16)*32;s.palette=(d>>8)&255;s.priority=d&3;
        s.kind=(p>>6)&7;s.x=signed10(p>>12);s.y=signed10(p>>22);s.flip_x=(p>>10)&1;s.flip_y=(p>>11)&1;s.limited=(p>>9)&1;
        while(anchor<anchor_count && anchors[anchor].end<=at)++anchor;
        if(!centered && anchor<anchor_count && anchors[anchor].begin<=at && at<anchors[anchor].end){s.x+=anchors[anchor].edge*left;s.anchored=true;}
        if(!s.kind)s.tile_data=r.bytes(s.tiles,s.width*s.height/2);
        while(mark<eote.marks.size() && eote.marks[mark].end<=at)++mark;
        pieces.push_back({s,mark<eote.marks.size() && eote.marks[mark].begin<=at?&eote.marks[mark]:nullptr});
    }
    insert(end);
    const auto limit=r.u32(0x803b930c);std::array<unsigned,224> used{},margin_used{};
    const auto add_sprite=[&](const Piece& piece)->bool {
        const auto& s=piece.s;
        std::array<bool,1024> blank{};
        if(limit && s.limited)for(unsigned n=0;n<s.height;++n){const int y=s.y+int(n);if(y<0 || y>=224)continue;
            auto& count=s.margin?margin_used[unsigned(y)]:used[unsigned(y)];if(count>=limit)blank[n]=true;else ++count;}
        if(s.kind || s.x+int(s.width)+left<-eote_pad || s.x+left>int(width)+eote_pad || s.y>224+eote_pad || s.y+int(s.height)<-eote_pad)return true;
        unsigned au,av;if(!eote_place(s.width,s.height,au,av))return false;
        const auto* colors=sprites.table(s.palette);bool any=false;
        for(unsigned y=0;y<s.height;++y) {
            auto* row=eote.atlas.data()+size_t(av+y)*EOTE_ATLAS_WIDTH+au;
            const unsigned py=s.flip_y?s.height-1-y:y;
            for(unsigned x=0;x<s.width;++x) {
                const auto i=blank[y]?0u:nibble(s.tile_data,s.width,s.flip_x?s.width-1-x:x,py);
                row[x]=i?eote_rgba(colors[i]):0u;any|=i!=0;
            }
        }
        if(!any)return true;
        EoteQuad q{};q.ix=int16_t(s.x+left);q.iy=int16_t(s.y+8);q.x=float(q.ix);q.y=float(q.iy);
        q.u=uint16_t(au);q.v=uint16_t(av);q.w=uint16_t(s.width);q.h=uint16_t(s.height);q.clip=s.anchored?0:below && q.iy+int(s.height)/2>=below?2:1;q.kind=EOTE_FIXED;
        const auto* m=piece.mark;
        if(m)q.owner=m->object;
        if(s.anchored) {                       // energy bars: remember where, they stay sharp
            const float a=q.x-2,b=q.y-2,c=q.x+q.w+2,d=q.y+q.h+2;unsigned n=0;
            for(;n<out.bar_count;++n){auto& o=out.bars[n];if(a<=o[2] && c>=o[0] && b<=o[3] && d>=o[1]){o[0]=std::min(o[0],a);o[1]=std::min(o[1],b);o[2]=std::max(o[2],c);o[3]=std::max(o[3],d);break;}}
            if(n==out.bar_count && n<4){auto& o=out.bars[out.bar_count++];o[0]=a;o[1]=b;o[2]=c;o[3]=d;}
        }
        // A box of text has no camera: it stands on the screen.
        const bool near=m && std::abs((m->camera_x>>8)-base_x)<=eote_pad && std::abs((m->camera_y>>8)-base_y)<=eote_pad;
        if(near && !m->hud && !s.anchored && !centered && !finite) {
            // The original shows floor((object - camera) / 256). Give the lost part back.
            const int32_t sx=m->x-m->camera_x,sy=m->y-m->camera_y;
            q.x+=float(sx-((sx>>8)<<8))/256.f;q.y+=float(sy-((sy>>8)<<8))/256.f;
            int32_t ox=m->x,oy=m->y;
            const auto old=eote.past.find(m->object);
            if(!cut && old!=eote.past.end() && eote.step-old->second.step<=4) {
                const int64_t age=int64_t(eote.step-old->second.step);
                ox=int32_t(m->x-(int64_t(m->x)-old->second.x)/age);oy=int32_t(m->y-(int64_t(m->y)-old->second.y)/age);
                if(std::abs(int64_t(ox)-m->x)>eote_pad*256 || std::abs(int64_t(oy)-m->y)>eote_pad*256){ox=m->x;oy=m->y;}
            }
            const bool still=ox==m->x && oy==m->y;
            q.kind=still?EOTE_WORLD:EOTE_MOVER;
            // WORLD and MOVER places are kept without the camera's own fraction; the drawer adds the camera.
            q.x+=float(m->camera_x-base_x*256)/256.f;q.y+=float(m->camera_y-base_y*256)/256.f;
            q.dx=float(ox-m->x)/256.f;q.dy=float(oy-m->y)/256.f;
        } else if(!m)++eote.unmatched;
        eote.quads.push_back(q);return true;
    };
    for(int priority=3;priority>=0;--priority) {
        for(int order=3;order>=0;--order)if(layers[unsigned(order)].width && layers[unsigned(order)].priority==unsigned(priority) && !add_layer(unsigned(order)))return false;
        for(const auto& p:pieces)if(p.s.priority==unsigned(priority) && !add_sprite(p))return false;
    }
    for(unsigned n=0;n<4;++n)if(!layers[n].width)eote.layers[n].valid=false;
    static FILE* const raw=std::getenv("EOTE_RAW")?std::fopen(std::getenv("EOTE_RAW"),"w"):nullptr;
    if(raw){std::fprintf(raw,"%llu %04x even %d room %d cam %d %d ground %d %d cut %d",(unsigned long long)eote.step,eote.scene,cx,room.active?int(room.maximum-room.origin):-1,whole,cy,gx,gy,int(cut));
        for(const auto& m:eote.marks)std::fprintf(raw," | %x %d %d c %d %d%s",m.object,m.x,m.y,m.camera_x,m.camera_y,m.hud?" hud":"");std::fputc('\n',raw);}
    for(const auto& m:eote.marks)if(!m.hud)eote.past[m.object]={eote.step,m.x,m.y,m.table};
    if(!(eote.step&255))for(auto i=eote.past.begin();i!=eote.past.end();)i=eote.step-i->second.step>16?eote.past.erase(i):std::next(i);
    out.quads=eote.quads.data();out.count=uint32_t(eote.quads.size());out.atlas=eote.atlas.data();out.atlas_rows=eote.shelf_y+eote.shelf_h;
    return true;
}
// The safety net: put the same pieces down on whole pixels, compare with the author's picture.
unsigned eote_differs(const uint8_t* author) {
    const auto& s=eote.out;std::vector<uint32_t> image(size_t(s.width)*240,0);
    const int c0=int(s.clip0),c1=int(s.clip1);
    for(int y=8;y<232;++y)for(int x=std::max(c0,0);x<std::min(c1,int(s.width));++x)image[size_t(y)*s.width+unsigned(x)]=eote.sky;
    for(const auto& q:eote.quads)for(int y=0;y<q.h;++y)for(int x=0;x<q.w;++x) {
        const int X=q.ix+x,Y=q.iy+y;if(Y<8 || Y>=232 || X<0 || X>=int(s.width) || (q.clip && (X<c0 || X>=c1)))continue;
        const auto c=eote.atlas[size_t(q.v+y)*EOTE_ATLAS_WIDTH+q.u+unsigned(x)];if(c)image[size_t(Y)*s.width+unsigned(X)]=c;
    }
    unsigned wrong=0;
    // While two rooms slide, and beside text, the edges beside the original 256 columns differ on purpose.
    const int inner=int(s.width-256)/2;
    for(size_t n=0;n<image.size();++n) {
        if(eote.edges){const int x=int(n%s.width);if(x<inner+eote.trim || x>=inner+256-eote.trim)continue;}
        uint32_t a;std::memcpy(&a,author+n*4,4);if((a&0xffffff)!=(image[n]&0xffffff))++wrong;
    }
    return wrong;
}
}
extern "C" void eote_scene_mark(WiiMm9Memory memory,uint32_t object,uint32_t camera,uint32_t begin,uint32_t end,int hud,
                                uint32_t margin0,uint32_t margin1) {
    if(begin==end && margin0==margin1)return;
    try {
        const Reader r{memory};const auto place=r.u32(object+0xc);
        eote.marks.push_back({begin,end,object,r.u32(object+8),int32_t(r.u32(place)),int32_t(r.u32(place+4)),
            int32_t(r.u32(camera+8)),int32_t(r.u32(camera+0xc)),hud!=0,margin0,margin1});
    }catch(const std::exception&){}
}
extern "C" void eote_scene_reset(void){eote.marks.clear();}
extern "C" void eote_scene_shake(int on){eote_shake=on!=0;}
// 1 as the game, 4 soft, 8 gentle.
extern "C" void eote_scene_camera(int steps){eote_steps=steps==8||steps==4?unsigned(steps):1u;}
// After a loaded state nothing was anywhere a step ago.
extern "C" void eote_scene_loaded(void) {
    eote.marks.clear();eote.past.clear();eote.layers={};eote.scene=~0u;eote.camera=eote.follow=eote.slide=false;
}
extern "C" const EoteScene* eote_scene_build(WiiMm9Memory memory,uint32_t width,const WiiMm9ViewLayout* layout,
                                             const uint8_t* author,int check) {
    try {
        if(!eote_build({memory},width,layout->margins,layout->margin_count,layout->anchors,layout->anchor_count))return nullptr;
    }catch(const std::exception& e){static bool said;if(!said)std::fprintf(stderr,"[eyes] scene: %s\n",e.what());said=true;eote.camera=false;return nullptr;}
    if(check && author) {
        const auto wrong=eote_differs(author);++eote.checked;
        if(wrong){++eote.wrong;eote.worst=std::max<uint64_t>(eote.worst,wrong);
            if(eote.wrong<=20 || check>1)std::fprintf(stderr,"[eyes] WRONG step %llu: %u pixels, scene %04x\n",(unsigned long long)eote.step,wrong,eote.scene);}
    }
    return &eote.out;
}
extern "C" void eote_scene_summary(void) {
    std::fprintf(stderr,"[eyes] steps %llu, checked %llu, WRONG %llu (worst %llu pixels), camera cuts %llu, camera apart from ground %llu, pieces without owner %llu, camera even %llu, stars even %llu, room slides even %llu, door slides %llu, camera gentle %llu (most %.2f pixels behind), steps in a shake %llu\n",
        (unsigned long long)eote.step,(unsigned long long)eote.checked,(unsigned long long)eote.wrong,(unsigned long long)eote.worst,
        (unsigned long long)eote.cuts,(unsigned long long)eote.mismatch_camera,(unsigned long long)eote.unmatched,(unsigned long long)eote.followed,(unsigned long long)eote.stars,(unsigned long long)eote.slides,(unsigned long long)eote.doors,(unsigned long long)eote.eased,double(eote.most)/256.0,(unsigned long long)eote.shakes);
}
