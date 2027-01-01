// SPDX-License-Identifier: GPL-3.0-or-later
// The engine's field timer, asked only when the screen does not give the time.
#define wii_pacing_on_field wii_pacing_on_field_timer
#include "src/pacing.cpp"
#undef wii_pacing_on_field
#include "scene.h"
#include <algorithm>
#include <array>
#include <chrono>
#include <cstdio>
#include <ctime>
extern "C" {
static EoteStepWait eote_wait;
// How long the game itself needs for a step, and which clock it waited for.
namespace {
struct Work {
    using Clock=std::chrono::steady_clock;
    Clock::time_point left{};bool running=false;double left_cpu=0;
    uint64_t screen=0,timer=0;double busy=0,cpu=0,screen_ms=0,timer_ms=0;
    std::array<uint64_t,26> ms{};
    static double since(Clock::time_point a,Clock::time_point b){return std::chrono::duration<double,std::milli>(b-a).count();}
    static double thread_cpu() {
#ifndef _WIN32
        timespec t;if(!clock_gettime(CLOCK_THREAD_CPUTIME_ID,&t))return double(t.tv_sec)*1e3+double(t.tv_nsec)/1e6;
#endif
        return 0;
    }
    ~Work() {
        const double n=double(screen+timer);if(n<1)return;
        std::fprintf(stderr,"[eyes] game: %llu fields by the screen, %llu by the old timer; usual ms: working %.2f (processor %.2f), waiting %.2f; working time:",
            (unsigned long long)screen,(unsigned long long)timer,busy/n,cpu/n,(screen_ms+timer_ms)/n);
        for(size_t i=0;i<ms.size();++i)if(ms[i])std::fprintf(stderr," %zu:%llu",i,(unsigned long long)ms[i]);
        std::fprintf(stderr,"\n");
    }
} work;
}
void eote_bind_clock(EoteStepWait wait){eote_wait=wait;}
void wii_pacing_on_field(WiiPacing* pacing,double period) {
    const auto start=Work::Clock::now();const double cpu=Work::thread_cpu();
    if(work.running) {
        const double ms=Work::since(work.left,start);
        if(ms<250){work.busy+=ms;work.cpu+=cpu-work.left_cpu;++work.ms[size_t(std::min(25.0,ms))];}
    }
    const bool screen=eote_wait && eote_wait();
    if(!screen)wii_pacing_on_field_timer(pacing,period);
    const auto end=Work::Clock::now();
    if(screen){++work.screen;work.screen_ms+=Work::since(start,end);}else{++work.timer;work.timer_ms+=Work::since(start,end);}
    work.left=end;work.running=true;work.left_cpu=Work::thread_cpu();
}
}
