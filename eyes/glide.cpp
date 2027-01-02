// SPDX-License-Identifier: GPL-3.0-or-later
// Easy on the Eyes, graphics side. The screen is the clock: every game step is
// shown for exactly n refreshes, each with its own picture, between the places
// of the step before (phase 0) and now (phase 1). Never beyond them.
#include "glide.hpp"
#include "scene.h"
#include "gfx/common.hpp"
#include "webgpu/gpu.hpp"
#include "logging.hpp"
#include "display_aspect.hpp"
#include <SDL3/SDL.h>
#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <mutex>
#include <thread>
#include <vector>
#if defined(_WIN32)
#define EOTE_EXPORT __declspec(dllexport)
#else
#define EOTE_EXPORT __attribute__((visibility("default")))
#endif
namespace aurora::webgpu {void set_fixed_present_aspect(uint32_t width,uint32_t height) noexcept;}
namespace aurora::gfx {
extern bool (*g_eotePresent)(wgpu::CommandEncoder&,const std::function<void(wgpu::CommandEncoder&)>&);
extern void (*g_eoteTick)();
}
namespace eote {
namespace gpu=aurora::webgpu;
using Clock=std::chrono::steady_clock;
struct Picture {
    EoteScene head{};
    std::vector<EoteQuad> quads;
    std::vector<uint32_t> atlas;
};
namespace {
const char* setting(const char* name){const char* v=std::getenv(name);return v && *v?v:nullptr;}
std::shared_ptr<const Picture> selected;
const gpu::TextureWithSampler* selected_instead=nullptr;
uint32_t shown_serial=0;
// ---- the clock -------------------------------------------------------------
std::mutex clock_mutex;std::condition_variable clock_changed;
uint64_t steps_submitted=0,steps_begun=0,steps_waited=0;
std::atomic<int> pictures{0};                     // per game step; 0 = not a screen we can follow
std::atomic<double> refresh_rate{0};
std::atomic<int> wanted{0};                       // pictures a second asked for, 0 = as many as the screen shows
// With fewer pictures than the screen could show, each one stays a little longer.
int apart(int n){const int w=wanted.load()/60;return w>0 && w<n && n%w==0?n/w:1;}
float phase_of(int i,int n){const int k=apart(n);return float((i+k-1)/k*k)/float(n);}
struct Pace {
    uint64_t steps=0,even=0,late_pictures=0;std::array<uint64_t,16> held{};
    Clock::time_point last{};bool running=false;double worst=0;FILE* file=nullptr;
    // Where the time of a step goes: waiting for the game, drawing, the screen
    // taking the picture. When a step is long, the part that grew most is to blame.
    enum {GAME,DRAW,SCREEN,PARTS};
    std::array<double,PARTS> now_ms{},mean{},sum{};std::array<uint64_t,PARTS> blame{};
    Clock::time_point mark{};
    void part(int which){const auto t=Clock::now();if(mark!=Clock::time_point{})now_ms[size_t(which)]+=std::chrono::duration<double,std::milli>(t-mark).count();mark=t;}
    ~Pace(){say();if(file)std::fclose(file);}
    void say()const {
        if(!steps)return;
        std::fprintf(stderr,"[eyes] screen %.2f Hz, %d pictures a step; %llu steps, %.2f %% even, longest %.1f ms; held:",
            refresh_rate.load(),pictures.load(),(unsigned long long)steps,100.0*double(even)/double(steps),worst);
        for(size_t n=0;n<held.size();++n)if(held[n])std::fprintf(stderr," %zu:%llu",n,(unsigned long long)held[n]);
        std::fprintf(stderr,"\n[eyes] long steps caused by: game %llu, drawing %llu, screen or desktop %llu; usual ms: waiting for the game %.2f, drawing %.2f, screen %.2f\n",
            (unsigned long long)blame[GAME],(unsigned long long)blame[DRAW],(unsigned long long)blame[SCREEN],
            sum[GAME]/double(steps),sum[DRAW]/double(steps),sum[SCREEN]/double(steps));
    }
    void step(Clock::time_point now,int n,double hz,bool moving) {
        if(running) {
            const double ms=std::chrono::duration<double,std::milli>(now-last).count();
            const int r=int(ms*hz/1000.0+0.5);
            if(ms<250){++steps;if(r==n)++even;++held[size_t(std::clamp(r,0,15))];worst=std::max(worst,ms);}
            if(ms<250) {
                size_t most=0;
                for(size_t k=0;k<PARTS;++k) {sum[k]+=now_ms[k];if(now_ms[k]-mean[k]>now_ms[most]-mean[most])most=k;}
                if(r>n)++blame[most];else for(size_t k=0;k<PARTS;++k)mean[k]+=(now_ms[k]-mean[k])*(steps<50?0.1:0.01);
            }
            if(file)std::fprintf(file,"%llu %.3f %d %d %.3f %.3f %.3f\n",(unsigned long long)steps,ms,r,moving?1:0,now_ms[GAME],now_ms[DRAW],now_ms[SCREEN]);
            if(!(steps%18000))say();
        } else if(const char* path=setting("EOTE_PACE_LOG"))if(!file)file=std::fopen(path,"w");
        last=now;running=true;now_ms={};
    }
};
Pace& pace(){static Pace p;return p;}
// ---- the drawer ------------------------------------------------------------
constexpr char shader[]=R"(
struct Info { extent:vec4<f32>, tint:vec4<f32> };
@group(0) @binding(0) var atlas:texture_2d<f32>;
@group(0) @binding(1) var<uniform> info:Info;
struct Out { @builtin(position) at:vec4<f32>, @location(0) @interpolate(flat) source:vec4<f32>, @location(1) @interpolate(flat) place:vec4<f32> };
@vertex fn vs(@builtin(vertex_index) n:u32,@location(0) place:vec4<f32>,@location(1) source:vec4<f32>)->Out {
    let corner=vec2<f32>(f32(n&1u),f32((n>>1u)&1u));
    let p=mix(place.xy,place.zw,corner);
    var out:Out;
    out.at=vec4<f32>(p.x*2.0/info.extent.x-1.0,1.0-p.y*2.0/info.extent.y,0.0,1.0);
    out.source=source;out.place=place;return out;
}
@fragment fn fs(in:Out)->@location(0) vec4<f32> {
    if(in.source.w>0.5){return vec4<f32>(in.source.rgb*info.tint.rgb,1.0);}
    let texel=in.source.xy+(in.at.xy-in.place.xy)/info.extent.zw;
    let color=textureLoad(atlas,vec2<i32>(floor(texel)),0);
    if(color.a<0.5){discard;}
    return vec4<f32>(color.rgb*info.tint.rgb,1.0);
})";
// Still softening: a screen that stands still looks a little like one that moves.
constexpr char soft_shader[]=R"(
struct Info { amount:vec4<f32>, bars:array<vec4<f32>,4> };
@group(0) @binding(0) var scene:texture_2d<f32>;
@group(0) @binding(1) var<uniform> info:Info;
@group(0) @binding(2) var smooth_sampler:sampler;
@vertex fn vs(@builtin(vertex_index) n:u32)->@builtin(position) vec4<f32> {
    return vec4<f32>(f32((n<<1u)&2u)*2.0-1.0,f32(n&2u)*2.0-1.0,0.0,1.0);
}
@fragment fn fs(@builtin(position) at:vec4<f32>)->@location(0) vec4<f32> {
    let here=textureLoad(scene,vec2<i32>(floor(at.xy)),0);
    for(var n=0;n<4;n++){let b=info.bars[n];if(at.x>=b.x && at.x<b.z && at.y>=b.y && at.y<b.w){return here;}}
    let size=vec2<f32>(textureDimensions(scene));
    var sum=vec3<f32>(0.0);
    for(var y=-1;y<=1;y++){for(var x=-1;x<=1;x++){
        let weight=f32((2-abs(x))*(2-abs(y)))/16.0;
        sum+=weight*textureSampleLevel(scene,smooth_sampler,(at.xy+vec2<f32>(f32(x),f32(y))*info.amount.yz)/size,0.0).rgb;
    }}
    return vec4<f32>(mix(here.rgb,sum,info.amount.x),1.0);
})";
std::atomic<int> tv{0};                           // 1 whole dots on a TV, 2 fill
std::atomic<int> softening{0};                    // percent, from the machine thread
struct Instance {float place[4],source[4];};
struct Panel {uint32_t serial,width,height;int place;std::vector<uint32_t> pixels;};
std::mutex panel_mutex;std::shared_ptr<const Panel> panel;       // from the machine thread
struct Drawer {
    wgpu::RenderPipeline pipeline;wgpu::Texture atlas;wgpu::TextureView atlas_view;
    wgpu::Buffer uniform,instances;uint64_t room=0;
    gpu::TextureWithSampler target;uint32_t kx=0,ky=0,uploaded=0;
    float unit_x=0,unit_y=0,at_x=0,at_y=0;bool exact=false;    // one game dot and the picture's corner, in ours
    std::vector<Instance> list;
    gpu::TextureWithSampler soft;gpu::TextureWithSampler* result=nullptr;     // result: what goes to the screen
    wgpu::RenderPipeline soft_pipeline;wgpu::Buffer soft_info;
    void soften(wgpu::CommandEncoder& encoder,const EoteScene& h,float amount) {
        if(!soft_pipeline) {
            wgpu::ShaderSourceWGSL source{};source.code=soft_shader;
            const wgpu::ShaderModuleDescriptor md{.nextInChain=&source,.label="Easy on the Eyes softening"};
            const auto module=gpu::g_device.CreateShaderModule(&md);
            const wgpu::ColorTargetState color{.format=wgpu::TextureFormat::RGBA8Unorm};
            const wgpu::FragmentState fragment{.module=module,.entryPoint="fs",.targetCount=1,.targets=&color};
            const wgpu::RenderPipelineDescriptor d{.label="Easy on the Eyes softening",.vertex={.module=module,.entryPoint="vs"},.fragment=&fragment};
            soft_pipeline=gpu::g_device.CreateRenderPipeline(&d);
            const wgpu::BufferDescriptor u{.usage=wgpu::BufferUsage::Uniform|wgpu::BufferUsage::CopyDst,.size=80};soft_info=gpu::g_device.CreateBuffer(&u);
        }
        if(!soft.texture || soft.size.width!=target.size.width || soft.size.height!=target.size.height) {
            soft.size=target.size;soft.format=target.format;
            const wgpu::TextureDescriptor d{.label="Easy on the Eyes soft picture",.usage=wgpu::TextureUsage::RenderAttachment|wgpu::TextureUsage::TextureBinding|
                wgpu::TextureUsage::CopySrc,.size=soft.size,.format=soft.format};
            soft.texture=gpu::g_device.CreateTexture(&d);soft.view=soft.texture.CreateView();soft.sampler=target.sampler;
        }
        // A quarter of a game pixel to each side, but at least one of ours.
        float info[20]{amount,std::max(1.f,float(kx)/4),std::max(1.f,float(ky)/4),0};
        for(uint32_t n=0;n<h.bar_count && n<4;++n)for(int k=0;k<4;++k)info[4+n*4+uint32_t(k)]=(k&1?at_y:at_x)+h.bars[n][k]*(k&1?unit_y:unit_x);
        gpu::g_queue.WriteBuffer(soft_info,0,info,sizeof info);
        const std::array entries{wgpu::BindGroupEntry{.binding=0,.textureView=target.view},wgpu::BindGroupEntry{.binding=1,.buffer=soft_info,.size=80},
            wgpu::BindGroupEntry{.binding=2,.sampler=target.sampler}};
        const wgpu::BindGroupDescriptor bd{.layout=soft_pipeline.GetBindGroupLayout(0),.entryCount=entries.size(),.entries=entries.data()};
        const std::array on{wgpu::RenderPassColorAttachment{.view=soft.view,.loadOp=wgpu::LoadOp::Clear,.storeOp=wgpu::StoreOp::Store,.clearValue={0,0,0,1}}};
        const wgpu::RenderPassDescriptor rd{.label="Easy on the Eyes softening",.colorAttachmentCount=1,.colorAttachments=on.data()};
        auto pass=encoder.BeginRenderPass(&rd);pass.SetPipeline(soft_pipeline);pass.SetBindGroup(0,gpu::g_device.CreateBindGroup(&bd));pass.Draw(3);pass.End();
        result=&soft;
    }
    void prepare() {
        if(pipeline)return;
        wgpu::ShaderSourceWGSL source{};source.code=shader;
        const wgpu::ShaderModuleDescriptor md{.nextInChain=&source,.label="Easy on the Eyes"};
        const auto module=gpu::g_device.CreateShaderModule(&md);
        const std::array attributes{wgpu::VertexAttribute{.format=wgpu::VertexFormat::Float32x4,.offset=0,.shaderLocation=0},
            wgpu::VertexAttribute{.format=wgpu::VertexFormat::Float32x4,.offset=16,.shaderLocation=1}};
        const wgpu::VertexBufferLayout layout{.stepMode=wgpu::VertexStepMode::Instance,.arrayStride=sizeof(Instance),
            .attributeCount=attributes.size(),.attributes=attributes.data()};
        const wgpu::ColorTargetState color{.format=wgpu::TextureFormat::RGBA8Unorm};
        const wgpu::FragmentState fragment{.module=module,.entryPoint="fs",.targetCount=1,.targets=&color};
        const wgpu::RenderPipelineDescriptor d{.label="Easy on the Eyes pieces",
            .vertex={.module=module,.entryPoint="vs",.bufferCount=1,.buffers=&layout},
            .primitive={.topology=wgpu::PrimitiveTopology::TriangleStrip},.fragment=&fragment};
        pipeline=gpu::g_device.CreateRenderPipeline(&d);
        const wgpu::TextureDescriptor td{.label="Easy on the Eyes atlas",.usage=wgpu::TextureUsage::TextureBinding|wgpu::TextureUsage::CopyDst,
            .size={EOTE_ATLAS_WIDTH,EOTE_ATLAS_ROWS,1},.format=wgpu::TextureFormat::RGBA8Unorm};
        atlas=gpu::g_device.CreateTexture(&td);atlas_view=atlas.CreateView();
        const wgpu::BufferDescriptor ud{.usage=wgpu::BufferUsage::Uniform|wgpu::BufferUsage::CopyDst,.size=32};uniform=gpu::g_device.CreateBuffer(&ud);
    }
    // Draw at the next whole number above the screen, shrink afterwards: even pixels (clean fill).
    void size(uint32_t width,uint32_t height) {
        const auto& c=gpu::g_graphicsConfig.surfaceConfiguration;
        // A TV: our picture has the screen's own dots, and every game dot the same whole
        // number of them. 342 x 3 = 1026: on 1024 one dot is cut off at each side.
        exact=tv.load()>0 && c.width>=width && c.height>=224;
        uint32_t want_w,want_h;
        if(exact) {
            kx=std::max(1u,uint32_t(float(c.width)*1.01f/float(width)));ky=std::max(1u,uint32_t(float(c.height)*1.01f/float(height)));
            unit_x=float(kx);unit_y=tv.load()==2?float(c.height)/224.f:float(ky);want_w=c.width;want_h=c.height;
            at_x=std::floor((float(want_w)-float(width)*unit_x)/2);at_y=std::floor((float(want_h)-float(height)*unit_y)/2);
        } else {
            const uint32_t x=std::clamp((c.width+width-1)/width,2u,10u),y=std::clamp((c.height+height-1)/height,2u,10u);
            kx=x;ky=y;unit_x=float(x);unit_y=float(y);at_x=at_y=0;want_w=width*x;want_h=height*y;
        }
        if(target.texture && target.size.width==want_w && target.size.height==want_h)return;
        target.size={want_w,want_h,1};target.format=wgpu::TextureFormat::RGBA8Unorm;
        const wgpu::TextureDescriptor d{.label="Easy on the Eyes picture",.usage=wgpu::TextureUsage::RenderAttachment|wgpu::TextureUsage::TextureBinding|
            wgpu::TextureUsage::CopySrc,.size=target.size,.format=target.format};
        target.texture=gpu::g_device.CreateTexture(&d);target.view=target.texture.CreateView();
        const wgpu::SamplerDescriptor s{.magFilter=wgpu::FilterMode::Linear,.minFilter=wgpu::FilterMode::Linear};target.sampler=gpu::g_device.CreateSampler(&s);
    }
    // The list of save states, or a short note: one small picture on top.
    wgpu::Texture sheet;wgpu::Buffer sheet_info,sheet_place;uint32_t sheet_serial=0;
    void draw_panel(wgpu::CommandEncoder& encoder,const Panel& p) {
        if(!sheet_info) {
            const wgpu::BufferDescriptor u{.usage=wgpu::BufferUsage::Uniform|wgpu::BufferUsage::CopyDst,.size=32};sheet_info=gpu::g_device.CreateBuffer(&u);
            const wgpu::BufferDescriptor v{.usage=wgpu::BufferUsage::Vertex|wgpu::BufferUsage::CopyDst,.size=sizeof(Instance)};sheet_place=gpu::g_device.CreateBuffer(&v);
        }
        if(sheet_serial!=p.serial) {
            sheet_serial=p.serial;const wgpu::Extent3D extent{p.width,p.height,1};
            const wgpu::TextureDescriptor d{.label="Easy on the Eyes list",.usage=wgpu::TextureUsage::TextureBinding|wgpu::TextureUsage::CopyDst,.size=extent,.format=wgpu::TextureFormat::RGBA8Unorm};
            sheet=gpu::g_device.CreateTexture(&d);const wgpu::TexelCopyTextureInfo to{.texture=sheet};
            const wgpu::TexelCopyBufferLayout from{.bytesPerRow=p.width*4,.rowsPerImage=p.height};
            gpu::g_queue.WriteTexture(&to,p.pixels.data(),p.pixels.size()*4,&from,&extent);
        }
        const float W=float(target.size.width),H=float(target.size.height);
        float scale=std::max(1.f,std::floor(H/(p.place?360.f:300.f)));
        while(scale>1 && (float(p.width)*scale>W || float(p.height)*scale>H))scale-=1;
        const float w=float(p.width)*scale,h=float(p.height)*scale,x=std::floor((W-w)/2),y=p.place?std::floor(H*0.96f-h):std::floor((H-h)/2);
        const Instance one{{x,y,x+w,y+h},{0,0,0,0}};const float info[8]{W,H,scale,scale,1,1,1,1};
        gpu::g_queue.WriteBuffer(sheet_place,0,&one,sizeof one);gpu::g_queue.WriteBuffer(sheet_info,0,info,sizeof info);
        const std::array entries{wgpu::BindGroupEntry{.binding=0,.textureView=sheet.CreateView()},wgpu::BindGroupEntry{.binding=1,.buffer=sheet_info,.size=32}};
        const wgpu::BindGroupDescriptor bd{.layout=pipeline.GetBindGroupLayout(0),.entryCount=entries.size(),.entries=entries.data()};
        const std::array on{wgpu::RenderPassColorAttachment{.view=result->view,.loadOp=wgpu::LoadOp::Load,.storeOp=wgpu::StoreOp::Store}};
        const wgpu::RenderPassDescriptor rd{.label="Easy on the Eyes list",.colorAttachmentCount=1,.colorAttachments=on.data()};
        auto pass=encoder.BeginRenderPass(&rd);pass.SetPipeline(pipeline);pass.SetBindGroup(0,gpu::g_device.CreateBindGroup(&bd));
        pass.SetVertexBuffer(0,sheet_place);pass.Draw(4,1);pass.End();
    }
    void draw(wgpu::CommandEncoder& encoder,const Picture& p,float phase) {
        const auto& h=p.head;prepare();size(h.width,h.height);
        if(uploaded!=h.serial) {
            const wgpu::TexelCopyTextureInfo to{.texture=atlas};
            const wgpu::TexelCopyBufferLayout from{.bytesPerRow=EOTE_ATLAS_WIDTH*4,.rowsPerImage=h.atlas_rows};
            const wgpu::Extent3D extent{EOTE_ATLAS_WIDTH,h.atlas_rows,1};
            if(h.atlas_rows)gpu::g_queue.WriteTexture(&to,p.atlas.data(),p.atlas.size()*4,&from,&extent);
            uploaded=h.serial;
        }
        const float X=unit_x,Y=unit_y,back=1.f-phase;
        const auto snap=[](float v,float k){return std::floor(v*k+0.5f);};
        const float cx=h.camera_x+back*h.camera_dx,cy=h.camera_y+back*h.camera_dy;
        const float scx=snap(cx,X),scy=snap(cy,Y);
        static FILE* const motion=setting("EOTE_MOTION")?std::fopen(setting("EOTE_MOTION"),"w"):nullptr;
        if(motion)std::fprintf(motion,"P %u %.2f %.4f %.4f\n",h.serial,double(phase),double(h.base_x)+double(scx/X),double(h.base_y)+double(scy/Y));
        float c0=h.clip0*X,c1=h.clip1*X;
        if(h.clip_moves){c0-=scx;c1-=scx;}
        float d0=h.below0*X,d1=h.below1*X;
        if(h.below_moves){d0-=scx;d1-=scx;}
        const float top=8*Y,bottom=232*Y,wide=float(h.width)*X;
        list.clear();
        // The empty background has a color too.
        const auto empty=[&](float a,float b,float t,float u) {
            a=std::max(a,0.f);b=std::min(b,wide);t=std::max(t,top);u=std::min(u,bottom);
            if(a<b && t<u)list.push_back({{a,t,b,u},{float(h.backdrop&255)/255.f,float((h.backdrop>>8)&255)/255.f,float((h.backdrop>>16)&255)/255.f,1}});
        };
        const float middle=h.below>0?h.below*Y-scy:bottom;
        empty(c0,c1,top,middle);if(h.below>0)empty(d0,d1,middle,bottom);
        const auto add=[&](float x,float y,const EoteQuad& q) {
            const float lo=q.clip==2?std::max(d0,0.f):q.clip?std::max(c0,0.f):0.f,hi=q.clip==2?std::min(d1,wide):q.clip?std::min(c1,wide):wide;
            if(x>=hi || x+q.w*X<=lo || y>=bottom || y+q.h*Y<=top)return;
            // Cut the piece at the room's edge; its texels keep their place.
            const float a=std::max(x,lo),b=std::min(x+q.w*X,hi),t=std::max(y,top),u=std::min(y+q.h*Y,bottom);
            list.push_back({{a,t,b,u},{float(q.u)+(a-x)/X,float(q.v)+(t-y)/Y,0,0}});
        };
        for(const auto& q:p.quads) {
            float x=q.x+back*q.dx,y=q.y+back*q.dy;
            if(q.kind==EOTE_WORLD){x=snap(x,X)-scx;y=snap(y,Y)-scy;}         // one with the ground
            else if(q.kind==EOTE_MOVER){x=snap(x-cx,X);y=snap(y-cy,Y);}      // its own way on the screen
            else{x=snap(x,X);y=snap(y,Y);}
            if(motion && q.kind!=EOTE_FIXED && q.owner)std::fprintf(motion,"S %x %d %.4f %.4f\n",q.owner,int(q.kind),double(x/X),double(y/Y));
            if(motion && q.kind==EOTE_FIXED && q.h<32 && q.w>300)std::fprintf(motion,"L %d %.4f\n",int(q.iy),double(x/X));
            add(x,y,q);
        }
        if(at_x!=0 || at_y!=0)for(auto& i:list){i.place[0]+=at_x;i.place[2]+=at_x;i.place[1]+=at_y;i.place[3]+=at_y;}
        const uint64_t bytes=std::max<uint64_t>(sizeof(Instance),list.size()*sizeof(Instance));
        // Each picture of a step is submitted before the next one is written.
        if(room<bytes){room=bytes*2;const wgpu::BufferDescriptor d{.usage=wgpu::BufferUsage::Vertex|wgpu::BufferUsage::CopyDst,.size=room};instances=gpu::g_device.CreateBuffer(&d);}
        if(!list.empty())gpu::g_queue.WriteBuffer(instances,0,list.data(),list.size()*sizeof(Instance));
        const auto part=[&](uint32_t c,int s){return float((c>>s)&255)/255.f;};
        const float info[8]{float(target.size.width),float(target.size.height),X,Y,part(h.tint,0),part(h.tint,8),part(h.tint,16),1};
        gpu::g_queue.WriteBuffer(uniform,0,info,sizeof info);
        const std::array entries{wgpu::BindGroupEntry{.binding=0,.textureView=atlas_view},wgpu::BindGroupEntry{.binding=1,.buffer=uniform,.size=32}};
        const wgpu::BindGroupDescriptor bd{.layout=pipeline.GetBindGroupLayout(0),.entryCount=entries.size(),.entries=entries.data()};
        const auto group=gpu::g_device.CreateBindGroup(&bd);
        const std::array black{wgpu::RenderPassColorAttachment{.view=target.view,.loadOp=wgpu::LoadOp::Clear,.storeOp=wgpu::StoreOp::Store,.clearValue={0,0,0,1}}};
        const wgpu::RenderPassDescriptor rd{.label="Easy on the Eyes",.colorAttachmentCount=1,.colorAttachments=black.data()};
        auto pass=encoder.BeginRenderPass(&rd);
        pass.SetPipeline(pipeline);pass.SetBindGroup(0,group);pass.SetVertexBuffer(0,instances);
        if(!list.empty())pass.Draw(4,uint32_t(list.size()));
        pass.End();result=&target;
        // At 60 pictures moving things are not softer than still ones in this way: nothing to match.
        const int n_now=pictures.load();const float amount=n_now/apart(std::max(n_now,1))<2?0.f:float(softening.load())/100.f*(h.still_before+(h.still-h.still_before)*phase);
        if(motion)std::fprintf(motion,"B %.4f\n",double(amount));
        if(amount>0.004f)soften(encoder,h,amount);
        std::shared_ptr<const Panel> list_now;{std::lock_guard lock(panel_mutex);list_now=panel;}
        if(list_now)draw_panel(encoder,*list_now);
    }
};
Drawer* drawer=nullptr;
// Pictures 2..n of the step on the screen. They go out when they are due, between
// the worker's other jobs: the game often waits for those jobs, and must never
// wait for pictures. Plain VSync puts them in line, one for each refresh.
struct Rest {
    std::shared_ptr<const Picture> picture;std::function<void(wgpu::CommandEncoder&)> callback;
    int next=0,count=0;Clock::time_point start{};uint32_t width=0,height=0;
};
Rest& rest(){static auto* r=new Rest;return *r;}
Clock::duration seconds(double s){return std::chrono::duration_cast<Clock::duration>(std::chrono::duration<double>(s));}
void show(wgpu::CommandEncoder& encoder,const Picture& picture,const std::function<void(wgpu::CommandEncoder&)>& callback,float phase,uint32_t width,uint32_t height) {
    pace().part(Pace::GAME);
    if(!drawer)drawer=new Drawer;
    drawer->draw(encoder,picture,phase);
    gpu::set_present_source_override(drawer->result);
    pace().part(Pace::DRAW);
    // Our texture has whole-number pixels; on the screen it takes the shape of the original's.
    if(drawer->exact){width=drawer->target.size.width;height=drawer->target.size.height;}
    const bool fill=SDL_GetHintBoolean("GCNLLR_GX_FILL_WINDOW",false);
    if(!fill)gpu::set_fixed_present_aspect(width,height);
    callback(encoder);
    if(!fill)gpu::set_fixed_present_aspect(0,0);
    gpu::set_present_source_override(selected_instead);
    pace().part(Pace::SCREEN);
}
void show_next() {
    auto& r=rest();const int i=r.next++;
    auto encoder=gpu::g_device.CreateCommandEncoder();
    show(encoder,*r.picture,r.callback,phase_of(i,r.count),r.width,r.height);
    if(r.next>r.count){r.picture=nullptr;r.callback=nullptr;r.next=r.count=0;}
}
void tick() {
    auto& r=rest();if(!r.next)return;
    // A little faster than the screen, so the line in front of it stays filled.
    if(Clock::now()>=r.start+seconds((r.next-1)*0.9/refresh_rate.load()))show_next();
}
bool present(wgpu::CommandEncoder& first,const std::function<void(wgpu::CommandEncoder&)>& callback) {
    while(rest().next)show_next();
    const int n=pictures.load();
    if(!enabled() || n<1)return false;
    const double hz=refresh_rate.load();
    // A hidden window takes no pictures and gives no time: keep the pace by hand.
    static Clock::time_point clock{};
    const auto now=Clock::now();
    if(clock<now)clock=now;
    else if(clock-now>seconds(4/hz))std::this_thread::sleep_until(clock-seconds(4/hz));
    clock+=seconds(n*0.995/hz);
    {std::lock_guard lock(clock_mutex);++steps_begun;}
    clock_changed.notify_all();
    auto picture=selected;
    if(!picture) {
        // The list is shown on any picture, also on one that is not ours (then on black).
        std::lock_guard lock(panel_mutex);
        if(panel && !panel->place) {
            static const auto black=[]{auto p=std::make_shared<Picture>();p->head={};p->head.width=342;p->head.height=240;p->head.tint=0xffffffffu;p->head.backdrop=0xff000000u;return p;}();
            picture=black;
        }
    }
    const bool fresh=picture && picture->head.serial!=shown_serial;
    if(picture)shown_serial=picture->head.serial;
    const auto start=Clock::now();
    uint32_t width=selected_instead?selected_instead->size.width:16,height=selected_instead?selected_instead->size.height:9;
    gcnllr::display_aspect::apply_dimensions(width,height);
    while(width>65535 || height>65535){width/=2;height/=2;}
    if(fresh) {
        show(first,*picture,callback,phase_of(1,n),width,height);
        if(n>1){auto& r=rest();r.picture=picture;r.callback=callback;r.next=2;r.count=n;r.start=start;r.width=width;r.height=height;}
        pace().step(Clock::now(),n,hz,true);
        return true;
    }
    for(int i=1;i<=n;++i) {
        wgpu::CommandEncoder later;wgpu::CommandEncoder* encoder=&first;
        if(i>1){later=gpu::g_device.CreateCommandEncoder();encoder=&later;}
        if(picture)show(*encoder,*picture,callback,1.f,width,height);
        else{pace().part(Pace::DRAW);callback(*encoder);pace().part(Pace::SCREEN);}
        if(i==1)pace().step(Clock::now(),n,hz,false);
    }
    return true;
}
void look_at_screen(SDL_Window* window) {
    static uint64_t calls=0;if(calls++%60)return;
    double hz=0;
    if(const char* v=setting("EOTE_HZ"))hz=std::atof(v);
    else if(window)if(const auto* mode=SDL_GetCurrentDisplayMode(SDL_GetDisplayForWindow(window)))hz=mode->refresh_rate;
    int n=int(hz/60.0+0.5);
    if(n<1 || n>8 || std::fabs(hz/n-60.0)>0.9)n=0;
    if(n!=pictures.load() || std::fabs(hz-refresh_rate.load())>0.01) {
        std::fprintf(stderr,"[eyes] screen %.3f Hz: %s",hz,n?"":"not a multiple of 60, the old clock stays\n");
        if(n)std::fprintf(stderr,"%d pictures for every game step\n",n);
    }
    refresh_rate=hz;pictures=n;
}
}
bool enabled(){static const bool on=[]{const char* v=setting("EOTE");return !v || std::strcmp(v,"0");}();return on;}
void submitted(SDL_Window* window) {
    if(!enabled())return;
    aurora::gfx::g_eotePresent=present;aurora::gfx::g_eoteTick=tick;look_at_screen(window);
    std::lock_guard lock(clock_mutex);++steps_submitted;
}
void select(std::shared_ptr<const Picture> p,const gpu::TextureWithSampler* instead_of){selected=std::move(p);selected_instead=instead_of;}
}
extern "C" EOTE_EXPORT int eote_scene_set(const EoteScene* s) {
    if(!eote::enabled() || !s)return 0;
    auto p=std::make_shared<eote::Picture>();p->head=*s;
    p->quads.assign(s->quads,s->quads+s->count);p->atlas.assign(s->atlas,s->atlas+size_t(EOTE_ATLAS_WIDTH)*s->atlas_rows);
    p->head.quads=nullptr;p->head.atlas=nullptr;eote::attach(std::move(p));return 1;
}
// The game waits here for the screen. It goes on as soon as its last picture
// begins to show, so the next one has a whole step to get ready.
extern "C" EOTE_EXPORT int eote_step_wait(void) {
    using namespace eote;
    if(!enabled() || pictures.load()<1)return 0;
    std::unique_lock lock(clock_mutex);
    if(steps_submitted==steps_waited)return 0;       // no picture in this field: the old clock
    steps_waited=steps_submitted;
    clock_changed.wait_for(lock,std::chrono::milliseconds(200),[]{return steps_begun>=steps_submitted;});
    return 1;
}
// The list of save states: place 0 in the middle, 1 a note near the bottom. Nothing = away.
extern "C" EOTE_EXPORT void eote_screen_set(int screen){eote::tv=screen;}
extern "C" EOTE_EXPORT void eote_rate_set(int pictures){eote::wanted=pictures;}
extern "C" EOTE_EXPORT int eote_rate_most(void){return eote::pictures.load()*60;}
extern "C" EOTE_EXPORT void eote_soften_set(int percent){eote::softening=std::clamp(percent,0,100);}
extern "C" EOTE_EXPORT int eote_panel_set(const uint32_t* pixels,uint32_t width,uint32_t height,int place) {
    std::shared_ptr<eote::Panel> p;
    if(pixels && width && height && width<=1024 && height<=1024) {
        static uint32_t serial=0;p=std::make_shared<eote::Panel>();p->serial=++serial;p->width=width;p->height=height;p->place=place;
        p->pixels.assign(pixels,pixels+size_t(width)*height);
    }
    std::lock_guard lock(eote::panel_mutex);eote::panel=std::move(p);return eote::enabled() && eote::pictures.load()>0;
}
