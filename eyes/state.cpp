// SPDX-License-Identifier: GPL-3.0-or-later
// Easy on the Eyes: save states. Nine slots with date and time, and an undo.
//
// A state is taken and given back only when the game rests: one picture is done
// and the next not begun, no Wii service is under way, no file is open. Everything
// the console remembers then lies in the parts listed in take(). Addresses of
// this program never go into a state, so it also loads after a restart and in a
// later build. The in-game save (the Wii's memory) is not part of it: loading a
// state never changes it.
//
// THE RULE: when a part changes its meaning, raise kVersion, even if no size changed.
extern "C" {
#include "wiillr/gx.h"
#include "wiillr/pacing.h"
#include "cpu/timing.h"
#include "cpu/native_boundary.h"
#include "cpu/native_code.h"
#include "memory/memory.h"
}
#include "state.h"
#include <SDL3/SDL.h>
#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <memory>
#include <string>
#include <thread>
#include <vector>
namespace {
namespace fs=std::filesystem;
using Bytes=std::vector<uint8_t>;
constexpr uint32_t kVersion=1;
constexpr int kSlots=9,kUndo=0;                     // 0 is the undo, 1 to 9 are hers
constexpr uint32_t tag(const char (&t)[5]){return uint32_t(uint8_t(t[0]))|uint32_t(uint8_t(t[1]))<<8|uint32_t(uint8_t(t[2]))<<16|uint32_t(uint8_t(t[3]))<<24;}
struct Head {
    char magic[8];uint32_t version,parts;int64_t when;uint64_t title,layout;
};
struct Part {uint32_t name=0;Bytes data;};
struct State {int64_t when=0;uint64_t title=0;std::vector<Part> parts;
    Part& part(uint32_t name){for(auto& p:parts)if(p.name==name)return p;parts.push_back({name,{}});return parts.back();}
    const Part* find(uint32_t name)const{for(const auto& p:parts)if(p.name==name)return &p;return nullptr;}
};
uint64_t mix(uint64_t h,uint64_t v){for(int n=0;n<8;++n)h=(h^((v>>(n*8))&255))*UINT64_C(1099511628211);return h;}
// Where the fields lie. A build with another arrangement refuses the state.
uint64_t layout() {
    uint64_t h=UINT64_C(14695981039346656037);
    for(const size_t v:{sizeof(WiiMachine),sizeof(CPUState),offsetof(WiiMachine,ipc),offsetof(WiiMachine,ios),offsetof(WiiMachine,mi),offsetof(WiiMachine,vi),
        offsetof(WiiMachine,dsp),offsetof(WiiMachine,ai),offsetof(WiiMachine,exi),offsetof(WiiMachine,di),offsetof(WiiMachine,si),offsetof(WiiMachine,cp),
        offsetof(WiiMachine,pe),offsetof(WiiMachine,gp),offsetof(WiiMachine,domains),offsetof(CPUState,spr),offsetof(CPUState,cycles),offsetof(CPUState,locked_cache_tag)})h=mix(h,v);
    return h;
}
uint64_t checksum(const uint8_t* p,size_t n) {
    uint64_t h=UINT64_C(0x9e3779b97f4a7c15)^n;
    for(;n>=8;p+=8,n-=8){uint64_t v;std::memcpy(&v,p,8);h=(h^v)*UINT64_C(0xff51afd7ed558ccd);h^=h>>32;}
    while(n--)h=(h^*p++)*UINT64_C(1099511628211);
    return h;
}
// ---- packing: the LZ4 block format, one megabyte at a time --------------------
constexpr size_t kBlock=size_t(1)<<20;
void number(Bytes& out,size_t n){while(n>=255){out.push_back(255);n-=255;}out.push_back(uint8_t(n));}
void pack_block(const uint8_t* in,size_t size,Bytes& out) {
    static thread_local std::vector<uint32_t> table;table.assign(1u<<15,0);
    const auto at=[&](size_t p){uint32_t v;std::memcpy(&v,in+p,4);return v;};
    size_t from=0,p=0;const size_t last=size>16?size-12:0;
    const auto run=[&](size_t literals,size_t match,size_t distance) {
        const size_t token=out.size();out.push_back(uint8_t((literals<15?literals:15)<<4));
        if(literals>=15)number(out,literals-15);
        out.insert(out.end(),in+from,in+from+literals);
        if(!match)return;
        out.push_back(uint8_t(distance));out.push_back(uint8_t(distance>>8));
        const size_t length=match-4;out[token]|=uint8_t(length<15?length:15);if(length>=15)number(out,length-15);
    };
    size_t miss=0;
    while(p<last) {
        auto& slot=table[(at(p)*2654435761u)>>17];const size_t before=slot;slot=uint32_t(p+1);
        if(before && p+1-before<65536 && at(before-1)==at(p)) {
            const size_t start=before-1;size_t length=4;while(p+length<size-5 && in[start+length]==in[p+length])++length;
            run(p-from,length,p-start);p+=length;from=p;miss=0;
        } else p+=1+(miss++>>6);
    }
    run(size-from,0,0);
}
bool open_block(const uint8_t* in,size_t size,uint8_t* out,size_t want) {
    size_t i=0,o=0;
    const auto more=[&](size_t& n){uint8_t b;do{if(i>=size)return false;b=in[i++];n+=b;}while(b==255);return true;};
    while(i<size) {
        const uint8_t token=in[i++];size_t n=token>>4;if(n==15 && !more(n))return false;
        if(n>size-i || n>want-o)return false;
        std::memcpy(out+o,in+i,n);i+=n;o+=n;if(i==size)break;
        if(size-i<2)return false;
        const size_t distance=size_t(in[i])|size_t(in[i+1])<<8;i+=2;if(!distance || distance>o)return false;
        size_t m=token&15;if(m==15 && !more(m))return false;m+=4;if(m>want-o)return false;
        if(distance>=m)std::memcpy(out+o,out+o-distance,m);else for(size_t k=0;k<m;++k)out[o+k]=out[o+k-distance];
        o+=m;
    }
    return o==want;
}
fs::path folder() {
    static const fs::path path=[]{
        const char* own=std::getenv("WIILLR_USER_DIR");const char* home=std::getenv("HOME");
        return (own && *own?fs::path(own):fs::path(home?home:".")/".local/share/megaman9-eote")/"states";}();
    return path;
}
fs::path file(int slot){return folder()/(slot==kUndo?std::string("undo.state"):"slot"+std::to_string(slot)+".state");}
void write_state(const State& s,int slot) {
    const auto start=std::chrono::steady_clock::now();
    try {
        fs::create_directories(folder());const auto path=file(slot);auto fresh=path;fresh+=".new";
        {
            std::ofstream out(fresh,std::ios::binary|std::ios::trunc);out.exceptions(std::ios::failbit|std::ios::badbit);
            Head h{{'M','M','9','E','O','T','E','1'},kVersion,uint32_t(s.parts.size()),s.when,s.title,layout()};
            out.write(reinterpret_cast<const char*>(&h),sizeof h);
            Bytes block;
            for(const auto& p:s.parts) {
                const uint64_t info[3]{p.name,p.data.size(),checksum(p.data.data(),p.data.size())};
                out.write(reinterpret_cast<const char*>(info),sizeof info);
                for(size_t at=0;at<p.data.size();at+=kBlock) {
                    const size_t n=std::min(kBlock,p.data.size()-at);block.clear();pack_block(p.data.data()+at,n,block);
                    const bool plain=block.size()>=n;const uint32_t size=uint32_t(plain?n:block.size())|(plain?0x80000000u:0);
                    out.write(reinterpret_cast<const char*>(&size),4);
                    out.write(reinterpret_cast<const char*>(plain?p.data.data()+at:block.data()),std::streamsize(size&0x7fffffffu));
                }
            }
            out.close();
        }
        // The old one goes only when the new one is complete.
        if(slot!=kUndo && fs::exists(path)){auto old=path;old+=".old";fs::rename(path,old);}
        fs::rename(fresh,path);
        std::fprintf(stderr,"[state] wrote %s, %.1f MB in %lld ms\n",path.filename().string().c_str(),double(fs::file_size(path))/1e6,
            (long long)std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now()-start).count());
    }catch(const std::exception& e){std::fprintf(stderr,"[state] NOT written: %s\n",e.what());}
}
bool read_state(int slot,State& s,std::string& why) {
    std::ifstream in(file(slot),std::ios::binary);if(!in){why="This slot is empty";return false;}
    Head h{};in.read(reinterpret_cast<char*>(&h),sizeof h);
    if(!in || std::memcmp(h.magic,"MM9EOTE1",8) || h.parts>32){why="This state is damaged";return false;}
    if(h.version!=kVersion || h.layout!=layout()){why="Made by another version";return false;}
    s.when=h.when;s.title=h.title;s.parts.clear();Bytes packed;
    for(uint32_t n=0;n<h.parts;++n) {
        uint64_t info[3];in.read(reinterpret_cast<char*>(info),sizeof info);
        if(!in || info[1]>(uint64_t(1)<<28)){why="This state is damaged";return false;}
        auto& p=s.part(uint32_t(info[0]));p.data.resize(size_t(info[1]));
        for(size_t at=0;at<p.data.size();at+=kBlock) {
            const size_t want=std::min(kBlock,p.data.size()-at);uint32_t size=0;in.read(reinterpret_cast<char*>(&size),4);
            const bool plain=size>>31;size&=0x7fffffffu;
            if(!in || size>want+want/8+64 || (plain && size!=want)){why="This state is damaged";return false;}
            if(plain)in.read(reinterpret_cast<char*>(p.data.data()+at),std::streamsize(size));
            else{packed.resize(size);in.read(reinterpret_cast<char*>(packed.data()),std::streamsize(size));if(in && !open_block(packed.data(),size,p.data.data()+at,want))in.setstate(std::ios::failbit);}
            if(!in){why="This state is damaged";return false;}
        }
        if(checksum(p.data.data(),p.data.size())!=info[2]){why="This state is damaged";return false;}
    }
    return true;
}
int64_t date_of(int slot) {
    std::ifstream in(file(slot),std::ios::binary);Head h{};in.read(reinterpret_cast<char*>(&h),sizeof h);
    return in && !std::memcmp(h.magic,"MM9EOTE1",8)?h.when:0;
}
std::string date(int64_t when){const time_t t=time_t(when);char text[32];std::strftime(text,sizeof text,"%b %d  %H:%M",std::localtime(&t));return text;}
// ---- the machine ---------------------------------------------------------------
// The places that hold addresses of this running program. They always stay.
struct Keep {
    std::vector<std::pair<void*,Bytes>> own;
    template<class T> void operator()(T& v){Bytes b(sizeof v);std::memcpy(b.data(),&v,sizeof v);own.emplace_back(&v,std::move(b));}
    void back(){for(auto& [p,b]:own)std::memcpy(p,b.data(),b.size());}
};
void keep_machine(Keep& k,WiiMachine& m) {
    k(m.pi.refresh_hook);k(m.pi.fifo_reset_hook);k(m.pi.reset_drive_hook);
    k(m.ios.gpio_out);k(m.ios.launch);k(m.ios.validate_launch);k(m.ios.launch_user);k(m.ios.di);k(m.ios.disc);k(m.ios.fs);k(m.ios.bluetooth);k(m.ios.hollywood);k(m.ios.network);
    k(m.ios_lle);k(m.vi.irq);k(m.vi.irq_user);k(m.vi.si_poll_hook);k(m.vi.si_poll_user);k(m.vi.si_poll_next);k(m.vi.field_hook);k(m.vi.field_hook_user);
    k(m.vi.scanout_hook);k(m.vi.scanout_hook_user);
    auto& d=m.dsp;k(d.registers.mem1);k(d.registers.audio_sink);k(d.registers.audio_user);k(d.registers.irq);k(d.registers.irq_user);
    k(d.engine);k(d.cpu);k(d.aram);k(d.output_sink);k(d.output_user);k(d.output_rate);
    k(m.ai.irq);k(m.ai.irq_user);
    auto& e=m.exi;k(e.adapter);k(e.rom);k(e.owned_rom);k(e.card);k(e.card_persist);k(e.card_persist_user);k(e.irq);k(e.irq_user);k(e.persist);k(e.persist_user);
    k(e.trace_irq);k(e.trace_card);k(e.trace_user);
    k(m.di.irq);k(m.di.irq_user);k(m.di.disc_file);k(m.si.irq);k(m.si.irq_user);k(m.pacing);
    k(m.hollywood.idle_dimming);k(m.hollywood.video_user);k(m.cp.irq);k(m.cp.irq_user);k(m.pe.irq);k(m.pe.irq_user);
    k(m.gp.pi);k(m.gp.cp);k(m.gp.drain);k(m.gp.drain_user);k(m.gx_native_owner);k(m.gx_fifo);k(m.gx_peek);k(m.gx_user);k(m.cpu);
    k(m.domains.advance);k(m.domains.deadline);k(m.domains.user);
}
void keep_cpu(Keep& k,CPUState& c) {
    k(c.external_read);k(c.external_write);k(c.external_read32);k(c.external_write32);k(c.instruction_fallback);k(c.host_call);k(c.external_user_data);
    k(c.ram);k(c.mem2);k(c.rom_window);
}
// Nothing half done anywhere?
const char* busy(const WiiGx* g) {
    const auto& m=*g->machine;const auto& c=*g->cpu;
    if(c.halted || c.exception || *ppc_native_decrementer_pending())return "processor";
    if(!eote_renderer_rest())return "picture";
    if(!m.ios.bluetooth || !m.dsp.engine || !m.dsp.aram)return "not started";
    if((m.ipc.x&1) || !eote_ios_rest(&m.ios))return "Wii service";
    if(eote_fs_open(m.ios.fs))return "open file";
    if(m.di.cmd_pending || m.gp.count)return "device";
    return nullptr;
}
void put(State& s,uint32_t name,const void* from,size_t size){auto& p=s.part(name).data;p.resize(size);std::memcpy(p.data(),from,size);}
bool take(WiiGx* g,State& s) {
    auto& m=*g->machine;auto& c=*g->cpu;if(!g->api->drain())return false;
    uint8_t mods[8192];const size_t mods_size=eote_mods_state(mods,sizeof mods,false);if(!mods_size)return false;
    uint8_t* sound=nullptr;uint8_t* remote=nullptr;size_t sound_size=0,remote_size=0;
    const bool ok=gcn_dsp_engine_capture(m.dsp.engine,&sound,&sound_size) && eote_bluetooth_save(m.ios.bluetooth,&remote,&remote_size);
    if(ok) {
        s.parts.reserve(16);                                       // the parts must not move below
        s.when=int64_t(std::time(nullptr));s.title=g->title;
        put(s,tag("MODS"),mods,mods_size);put(s,tag("DSP "),sound,sound_size);put(s,tag("BLUE"),remote,remote_size);
        // The big ones side by side: the game stands still meanwhile.
        for(const auto name:{tag("MEM1"),tag("MEM2"),tag("ARAM")})s.part(name);
        {
            auto& high=s.part(tag("MEM2")).data;high.resize(c.mem2_size);const size_t half=c.mem2_size/2;
            std::thread a([&]{std::memcpy(high.data(),c.mem2,half);}),d([&]{std::memcpy(high.data()+half,c.mem2+half,c.mem2_size-half);});
            std::thread b([&]{put(s,tag("ARAM"),m.dsp.aram,0x1000000);});
            put(s,tag("MEM1"),c.ram,c.ram_size);a.join();b.join();d.join();
        }
        uint32_t size=0;const auto* l1=gcn_mem_locked_l1(&c,&size);put(s,tag("L1  "),l1,size);
        // Addresses out: a state must never hold one.
        auto& cpu=s.part(tag("CPU ")).data;cpu.resize(sizeof c);auto& machine=s.part(tag("MACH")).data;machine.resize(sizeof m);
        {Keep k;keep_cpu(k,c);for(auto& [p,b]:k.own)std::memset(p,0,b.size());std::memcpy(cpu.data(),&c,sizeof c);k.back();}
        {Keep k;keep_machine(k,m);for(auto& [p,b]:k.own)std::memset(p,0,b.size());std::memcpy(machine.data(),&m,sizeof m);k.back();}
        if(std::getenv("EOTE_STATE_TEST"))for(const auto* part:{&cpu,&machine})for(size_t n=0;n+8<=part->size();n+=8) {
            uint64_t v;std::memcpy(&v,part->data()+n,8);
            if((v>>40)>=0x55 && (v>>40)<=0x7f)std::fprintf(stderr,"[state] TEST: looks like an address: %s +%zu %llx\n",part==&cpu?"cpu":"machine",n,(unsigned long long)v);
        }
    }
    std::free(sound);std::free(remote);return ok;
}
bool give(WiiGx* g,const State& s) {
    auto& m=*g->machine;auto& c=*g->cpu;
    const auto part=[&](uint32_t name,size_t size)->const Bytes*{const auto* p=s.find(name);return p && (!size || p->data.size()==size)?&p->data:nullptr;};
    uint32_t l1_size=0;auto* l1=gcn_mem_locked_l1(&c,&l1_size);
    const auto *mem1=part(tag("MEM1"),c.ram_size),*mem2=part(tag("MEM2"),c.mem2_size),*aram=part(tag("ARAM"),0x1000000),*lock=part(tag("L1  "),l1_size),
        *cpu=part(tag("CPU "),sizeof c),*machine=part(tag("MACH"),sizeof m),*sound=part(tag("DSP "),0),*remote=part(tag("BLUE"),0),*mods=part(tag("MODS"),0);
    if(!mem1 || !mem2 || !aram || !lock || !cpu || !machine || !sound || !remote || !mods || s.title!=g->title || !g->api->drain())return false;
    std::memcpy(c.ram,mem1->data(),mem1->size());std::memcpy(c.mem2,mem2->data(),mem2->size());
    std::memcpy(m.dsp.aram,aram->data(),aram->size());std::memcpy(l1,lock->data(),lock->size());
    {Keep k;keep_cpu(k,c);std::memcpy(static_cast<void*>(&c),cpu->data(),sizeof c);k.back();}
    {Keep k;keep_machine(k,m);std::memcpy(static_cast<void*>(&m),machine->data(),sizeof m);k.back();}
    *const_cast<bool*>(ppc_native_decrementer_pending())=false;          // none was waiting when it was taken
    Bytes own=*mods;
    const bool ok=gcn_dsp_engine_restore(m.dsp.engine,sound->data(),sound->size()) &&
        eote_bluetooth_load(m.ios.bluetooth,remote->data(),remote->size()) && eote_mods_state(own.data(),own.size(),true);
    // The memory is another one now: every copy of it has to be looked at again.
    gcn_native_code_invalidate(0x80000000u,c.ram_size);gcn_native_code_invalidate(0x90000000u,c.mem2_size);
    gcn_domains_changed(&m.domains,GCN_DOMAIN_WII_ALL);
    eote_renderer_loaded();
    g->last_service=c.cycles;g->scanouts=m.fields;g->input_sent=false;wii_pacing_reset(&m.pacing);
    return ok;
}
// ---- what she sees ---------------------------------------------------------------
using Panel=int(*)(const uint32_t*,uint32_t,uint32_t,int);
struct Ui {
    enum Wish {NONE,SAVE,LOAD,LIST,COMFORT};
    Wish wish=NONE;int slot=1,wish_slot=1;   // the line in the list, and what was asked for
    int quick=1;              // L2 and R2: the slot used last, never the undo
    unsigned wish_left=0;bool open=false;
    uint32_t before=0;uint64_t field=~uint64_t(0),test_field=0;unsigned note_left=0;bool hold=false;
    // One set of pages is kept ready: asking the system for fresh ones takes longer than copying.
    std::shared_ptr<State> spare;std::thread writer;Panel panel=nullptr;bool looked=false,warm=false;
    ~Ui(){if(writer.joinable())writer.join();}
} ui;
void hide(WiiGx*){if(ui.panel)ui.panel(nullptr,0,0,0);}
struct Line {std::string text;uint32_t color;int x;int y;bool mark;};
bool draw(const std::vector<Line>& lines,int width,int height,int place) {
    if(!ui.panel)return false;
    bool shown=false;
    SDL_Surface* surface=SDL_CreateSurface(width,height,SDL_PIXELFORMAT_RGBA32);SDL_Renderer* r=surface?SDL_CreateSoftwareRenderer(surface):nullptr;
    if(r) {
        const auto color=[&](uint32_t c){SDL_SetRenderDrawColor(r,uint8_t(c>>16),uint8_t(c>>8),uint8_t(c),255);};
        color(0x10141c);SDL_RenderClear(r);color(0x3a4458);const SDL_FRect frame{0,0,float(width),float(height)};SDL_RenderRect(r,&frame);
        for(const auto& l:lines) {
            if(l.mark){color(0x26304a);const SDL_FRect bar{4,float(l.y-3),float(width-8),14};SDL_RenderFillRect(r,&bar);}
            color(l.color);SDL_RenderDebugText(r,float(l.x),float(l.y),l.text.c_str());
        }
        SDL_RenderPresent(r);shown=ui.panel(static_cast<const uint32_t*>(surface->pixels),uint32_t(width),uint32_t(height),place)!=0;
    }
    if(r)SDL_DestroyRenderer(r);
    if(surface)SDL_DestroySurface(surface);
    return shown;
}
void note(const std::string& text){draw({{text,0xd8dce4,8,7,false}},int(text.size())*8+16,22,1);ui.note_left=150;std::fprintf(stderr,"[state] %s\n",text.c_str());}
std::string name(int slot){return slot==kUndo?"Undo":"Slot "+std::to_string(slot);}
bool draw_list() {
    std::vector<Line> lines{{"SAVE STATES",0xd8dce4,12,10,false}};int y=32;
    for(int n=1;n<=kSlots+1;++n,y+=16) {
        const int slot=n>kSlots?kUndo:n;const int64_t when=date_of(slot);
        // Green: there is one. Grey: empty.
        lines.push_back({name(slot),0xd8dce4,16,y,slot==ui.slot});lines.push_back({when?date(when):"empty",when?0x90e090u:0x606878u,84,y,false});
    }
    lines.push_back({"Cross / Enter   load",0xa0a8b8,12,y+8,false});lines.push_back({"Square / S      save",0xa0a8b8,12,y+20,false});
    lines.push_back({"Circle / Esc    close",0xa0a8b8,12,y+32,false});
    return draw(lines,208,y+50,0);
}
// ---- the comfort box, kept in comfort.cfg ----
struct Choice {const char* name;int value;};
struct Row {const char* title;const char* key;const char* test;std::vector<Choice> choices;int now;};
enum {CAMERA,SHAKE,SOFTEN,PICTURES,SCREEN,ROWS};
struct Comfort {
    Row rows[ROWS]={{"Camera","camera","EOTE_CAMERA",{{"As the game",1},{"Soft",4},{"Gentle",8}},2},
        {"Screen shake","shake","EOTE_SHAKE",{{"Off",0},{"As the game",1}},0},
        {"Still softening","soften","EOTE_SOFTEN",{{"Off",0},{"Light",40},{"Medium",55},{"Strong",70}},2},
        {"Pictures a second","pictures","EOTE_PICTURES",{{"60",60},{"120",120},{"240",0}},2},
        {"Screen","screen","EOTE_SCREEN",{{"Monitor",0},{"Plasma / TV",1},{"TV, fill",2}},0}};
    int row=0;bool known=false;void (*soften)(int)=nullptr;void (*rate)(int)=nullptr;int (*most)()=nullptr;void (*screen)(int)=nullptr;
    int value(int n)const{return rows[n].choices[size_t(rows[n].now)].value;}
} comfort;
void comfort_apply() {
    eote_scene_camera(comfort.value(CAMERA));eote_scene_shake(comfort.value(SHAKE));
    if(comfort.soften)comfort.soften(comfort.value(SOFTEN));
    if(comfort.rate)comfort.rate(comfort.value(PICTURES));
    if(comfort.screen)comfort.screen(comfort.value(SCREEN));
}
fs::path comfort_file(){return folder().parent_path()/"comfort.cfg";}
void comfort_pick(Row& row,int value){for(size_t n=0;n<row.choices.size();++n)if(row.choices[n].value==value)row.now=int(n);}
void comfort_read() {
    std::ifstream in(comfort_file());std::string word;int value=0;comfort.known=bool(in);
    bool screen=false;
    while(in>>word>>value)for(auto& row:comfort.rows)if(word==row.key){comfort_pick(row,value);screen|=word=="screen";}
    // Never chosen: 1024x768 at 60 is how a plasma with wide glass introduces itself.
    if(const SDL_DisplayMode* mode=screen?nullptr:SDL_GetDesktopDisplayMode(SDL_GetPrimaryDisplay()))
        if(mode->w==1024 && mode->h==768 && mode->refresh_rate<61)comfort_pick(comfort.rows[SCREEN],1);
    for(auto& row:comfort.rows)if(const char* v=std::getenv(row.test)) {                       // tests, for one run
        const std::string w=v;comfort_pick(row,w=="monitor"?0:w=="tv"?1:w=="tvfill"?2:std::atoi(v));
    }
    std::fprintf(stderr,"[eyes] comfort:");for(int n=0;n<ROWS;++n)std::fprintf(stderr," %s %s",comfort.rows[n].key,comfort.rows[n].choices[size_t(comfort.rows[n].now)].name);std::fputc('\n',stderr);
}
void comfort_write(){std::ofstream out(comfort_file());for(int n=0;n<ROWS;++n)out<<comfort.rows[n].key<<' '<<comfort.value(n)<<'\n';comfort.known=true;}
int comfort_most(){const int m=comfort.most?comfort.most():0;return m>0?m:60;}
bool draw_comfort() {
    std::vector<Line> lines{{"COMFORT",0xd8dce4,12,10,false}};const int most=comfort_most(),want=comfort.value(PICTURES),shown=want && want<most?want:most;
    for(int n=0;n<ROWS;++n) {
        const auto& row=comfort.rows[n];const int y=34+n*18;std::string text=row.choices[size_t(row.now)].name;uint32_t color=0x90e090;
        if(n==PICTURES){text=std::to_string(shown);if(most==60)color=0x909aa8;}
        if(n==SOFTEN && shown<=60){text="Not at 60";color=0x909aa8;}
        lines.push_back({row.title,0xd8dce4,16,y,comfort.row==n});lines.push_back({"< "+text+" >",color,168,y,false});
    }
    const int y=34+ROWS*18+6;
    lines.push_back({"Up / Down       choose",0xa0a8b8,12,y,false});lines.push_back({"Left / Right    change",0xa0a8b8,12,y+12,false});lines.push_back({"Circle / Esc    close",0xa0a8b8,12,y+24,false});
    return draw(lines,296,y+42,1);
}
void comfort_change(int way) {
    auto& row=comfort.rows[comfort.row];const int last=int(row.choices.size())-1,most=comfort_most();
    if(comfort.row==PICTURES) {
        // Only what this screen can show evenly.
        int n=row.now;if(row.choices[size_t(n)].value>=most)n=last;
        for(n+=way;n>=0 && n<last && (row.choices[size_t(n)].value>=most || most%row.choices[size_t(n)].value);)n+=way;
        if(n>=0 && n<=last)row.now=n;
    } else row.now=std::clamp(row.now+way,0,last);
    comfort_apply();draw_comfort();
}
enum : uint32_t {LEFT=256,RIGHT=512,COMFORT=1024,UP=1,DOWN=2,DO_LOAD=4,DO_SAVE=8,CLOSE=16,LIST=32,KEY_SAVE=64,KEY_LOAD=128};
uint32_t buttons() {
    uint32_t b=0;if(!SDL_GetKeyboardFocus())return 0;
    int count=0;const bool* k=SDL_GetKeyboardState(&count);const auto key=[&](SDL_Scancode c){return k && int(c)<count && k[c];};
    if(key(SDL_SCANCODE_F5))b|=KEY_SAVE;if(key(SDL_SCANCODE_F6))b|=KEY_LOAD;if(key(SDL_SCANCODE_F7))b|=LIST;if(key(SDL_SCANCODE_F8))b|=COMFORT;
    if(key(SDL_SCANCODE_LEFT))b|=LEFT;if(key(SDL_SCANCODE_RIGHT))b|=RIGHT;
    if(key(SDL_SCANCODE_UP))b|=UP;if(key(SDL_SCANCODE_DOWN))b|=DOWN;if(key(SDL_SCANCODE_RETURN))b|=DO_LOAD;if(key(SDL_SCANCODE_S))b|=DO_SAVE;if(key(SDL_SCANCODE_ESCAPE))b|=CLOSE;
    int pads=0;SDL_JoystickID* ids=SDL_GetGamepads(&pads);
    for(int n=0;n<pads;++n)if(SDL_Gamepad* p=SDL_GetGamepadFromID(ids[n])) {
        const auto held=[&](SDL_GamepadButton c){return SDL_GetGamepadButton(p,c);};
        if(SDL_GetGamepadAxis(p,SDL_GAMEPAD_AXIS_LEFT_TRIGGER)>20000)b|=KEY_SAVE;
        if(SDL_GetGamepadAxis(p,SDL_GAMEPAD_AXIS_RIGHT_TRIGGER)>20000)b|=KEY_LOAD;
        if(held(SDL_GAMEPAD_BUTTON_TOUCHPAD) || held(SDL_GAMEPAD_BUTTON_RIGHT_STICK))b|=LIST;
        if(held(SDL_GAMEPAD_BUTTON_LEFT_STICK))b|=COMFORT;
        if(held(SDL_GAMEPAD_BUTTON_DPAD_LEFT) || SDL_GetGamepadAxis(p,SDL_GAMEPAD_AXIS_LEFTX)<-20000)b|=LEFT;
        if(held(SDL_GAMEPAD_BUTTON_DPAD_RIGHT) || SDL_GetGamepadAxis(p,SDL_GAMEPAD_AXIS_LEFTX)>20000)b|=RIGHT;
        if(held(SDL_GAMEPAD_BUTTON_DPAD_UP) || SDL_GetGamepadAxis(p,SDL_GAMEPAD_AXIS_LEFTY)<-20000)b|=UP;
        if(held(SDL_GAMEPAD_BUTTON_DPAD_DOWN) || SDL_GetGamepadAxis(p,SDL_GAMEPAD_AXIS_LEFTY)>20000)b|=DOWN;
        if(held(SDL_GAMEPAD_BUTTON_SOUTH))b|=DO_LOAD;if(held(SDL_GAMEPAD_BUTTON_WEST))b|=DO_SAVE;if(held(SDL_GAMEPAD_BUTTON_EAST))b|=CLOSE;
    }
    SDL_free(ids);return b;
}
bool anything_held() {
    int count=0;const bool* k=SDL_GetKeyboardState(&count);for(int n=0;k && n<count;++n)if(k[n])return true;
    int pads=0;bool held=false;SDL_JoystickID* ids=SDL_GetGamepads(&pads);
    for(int n=0;n<pads;++n)if(SDL_Gamepad* p=SDL_GetGamepadFromID(ids[n])) {
        for(int b=0;b<SDL_GAMEPAD_BUTTON_COUNT;++b)held|=SDL_GetGamepadButton(p,SDL_GamepadButton(b));
        held|=std::abs(SDL_GetGamepadAxis(p,SDL_GAMEPAD_AXIS_LEFTX))>12000 || std::abs(SDL_GetGamepadAxis(p,SDL_GAMEPAD_AXIS_LEFTY))>12000;
    }
    SDL_free(ids);return held;
}
void wish(Ui::Wish what,int slot) {
    if(what==Ui::SAVE && slot==kUndo){note("Undo is made by itself");return;}
    if(what==Ui::LOAD && !date_of(slot)){note(name(slot)+" is empty");return;}
    ui.wish=what;ui.wish_slot=slot;ui.wish_left=180;
}
void write_behind(std::shared_ptr<State> s,int slot) {
    if(ui.writer.joinable())ui.writer.join();
    ui.writer=std::thread([s,slot]{write_state(*s,slot);ui.spare=s;});
}
void act(WiiGx* g) {
    const auto start=std::chrono::steady_clock::now();const auto what=ui.wish;const int slot=ui.wish_slot;ui.wish=Ui::NONE;
    const auto ms=[&]{return (long long)std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now()-start).count();};
    if(ui.writer.joinable())ui.writer.join();                          // never read a slot that is being written
    auto now=ui.spare?std::move(ui.spare):std::make_shared<State>();ui.spare=nullptr;
    if(what==Ui::SAVE) {
        if(!take(g,*now)){note("Could not save");return;}
        ui.quick=slot;note(name(slot)+" saved   "+date(now->when));ui.test_field=g->machine->fields+200;std::fprintf(stderr,"[state] taken in %lld ms\n",ms());write_behind(now,slot);return;
    }
    State wanted;std::string why;
    if(!read_state(slot,wanted,why)){note(why);return;}
    if(!take(g,*now)){note("Could not load");return;}                   // first the way back
    if(!give(g,wanted)) {
        const bool back=give(g,*now);note(back?"Could not load, nothing changed":"Could not load");if(!back)g->cpu->halted=true;return;
    }
    if(slot!=kUndo)ui.quick=slot;
    note(name(slot)+" loaded   "+date(wanted.when));ui.test_field=g->machine->fields+200;std::fprintf(stderr,"[state] given back in %lld ms\n",ms());
    write_behind(now,kUndo);
}
// The list. The game stands still meanwhile.
bool list(WiiGx* g,bool (*show)(WiiGx*),bool easy) {
    ui.note_left=0;if(!(easy?draw_comfort():draw_list()))return true;      // nothing to see: do not stop the game
    bool stay=true;
    while(stay) {
        if(g->api->service && !g->api->service())return false;
        GcnllrNativeGxStatus status{};g->api->status(&status);if(status.quit){g->quit=true;break;}
        if(!show(g))return false;
        wii_pacing_on_field(&g->machine->pacing,1001.0/60000.0);
        const uint32_t now=buttons(),pressed=now&~ui.before;ui.before=now;
        if(easy) {
            if(pressed&UP)comfort.row=(comfort.row+ROWS-1)%ROWS;
            if(pressed&DOWN)comfort.row=(comfort.row+1)%ROWS;
            if(pressed&(UP|DOWN))draw_comfort();
            if(pressed&(LEFT|RIGHT))comfort_change(pressed&RIGHT?1:-1);
            if(pressed&(CLOSE|COMFORT|DO_LOAD)){hide(g);comfort_write();stay=false;}
            continue;
        }
        const int row=ui.slot==kUndo?kSlots+1:ui.slot;int next=row;
        if(pressed&UP)next=row>1?row-1:kSlots+1;if(pressed&DOWN)next=row<=kSlots?row+1:1;
        if(next!=row){ui.slot=next>kSlots?kUndo:next;draw_list();}
        if(pressed&(CLOSE|LIST)){hide(g);stay=false;}
        else if(pressed&(DO_LOAD|KEY_LOAD)){hide(g);wish(Ui::LOAD,ui.slot);stay=false;}
        else if(pressed&(DO_SAVE|KEY_SAVE)){hide(g);wish(Ui::SAVE,ui.slot);stay=false;}
    }
    ui.hold=true;return true;
}
}
extern "C" int eote_tv(void){return comfort.value(SCREEN);}
extern "C" bool eote_states_hold(void){return ui.hold;}
extern "C" bool eote_states_tick(WiiGx* g,bool (*show)(WiiGx*)) {
    if(!g->visible || !g->machine || g->quit)return true;
    if(ui.wish!=Ui::NONE) {
        if(const char* why=busy(g)){if(!ui.wish_left){ui.wish=Ui::NONE;std::fprintf(stderr,"[state] not now: %s\n",why);note("Not possible here, try again");}}
        else if(ui.wish==Ui::LIST || ui.wish==Ui::COMFORT){const bool easy=ui.wish==Ui::COMFORT;ui.wish=Ui::NONE;if(!list(g,show,easy))return false;}
        else act(g);
    }
    static const bool test=std::getenv("EOTE_STATE_TEST")!=nullptr;
    if(test && ui.test_field && g->machine->fields>=ui.test_field && !busy(g)) {
        ui.test_field=0;State s;if(take(g,s)){std::fprintf(stderr,"[state] TEST field %llu cycles %llu:",(unsigned long long)g->machine->fields,(unsigned long long)g->cpu->cycles);
            for(const auto& p:s.parts)std::fprintf(stderr," %.4s %016llx",reinterpret_cast<const char*>(&p.name),(unsigned long long)checksum(p.data.data(),p.data.size()));std::fputc('\n',stderr);}
    }
    if(ui.field==g->machine->fields)return true;
    ui.field=g->machine->fields;if(ui.wish_left)--ui.wish_left;
    if(!ui.looked) {
        ui.looked=true;ui.panel=reinterpret_cast<Panel>(eote_library_symbol(g,"eote_panel_set"));
        comfort.soften=reinterpret_cast<void (*)(int)>(eote_library_symbol(g,"eote_soften_set"));
        comfort.rate=reinterpret_cast<void (*)(int)>(eote_library_symbol(g,"eote_rate_set"));comfort.most=reinterpret_cast<int (*)()>(eote_library_symbol(g,"eote_rate_most"));
        comfort.screen=reinterpret_cast<void (*)(int)>(eote_library_symbol(g,"eote_screen_set"));
        comfort_read();comfort_apply();
    }
    // Until the box has been used once, say where it is.
    static unsigned hello=0;if(!comfort.known && ui.panel && hello<400 && ++hello==400 && !ui.note_left)note("Comfort menu: left stick click or F8");
    if(ui.note_left && !--ui.note_left)hide(g);
    if(!ui.warm) {
        ui.warm=true;int64_t newest=0;
        for(int n=1;n<=kSlots;++n)if(const auto d=date_of(n);d>newest){newest=d;ui.quick=ui.slot=n;}
        const size_t sizes[]{g->cpu->ram_size,g->cpu->mem2_size,0x1000000};
        ui.writer=std::thread([=]{auto s=std::make_shared<State>();s->parts.reserve(16);const uint32_t names[]{tag("MEM1"),tag("MEM2"),tag("ARAM")};
            for(int n=0;n<3;++n)s->part(names[n]).data.resize(sizes[n]);ui.spare=s;});
    }
    if(ui.hold && !anything_held())ui.hold=false;
    uint32_t now=buttons(),pressed=now&~ui.before;ui.before=now;
    if(pressed&KEY_SAVE)wish(Ui::SAVE,ui.quick);
    else if(pressed&KEY_LOAD)wish(Ui::LOAD,ui.quick);
    else if((pressed&LIST) && ui.panel){ui.wish=Ui::LIST;ui.wish_left=180;}
    else if((pressed&COMFORT) && ui.panel){ui.wish=Ui::COMFORT;ui.wish_left=180;}
    return true;
}
