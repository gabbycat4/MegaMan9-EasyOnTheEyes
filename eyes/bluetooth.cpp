// SPDX-License-Identifier: GPL-2.0-or-later
// The virtual Wii Remote. The game remembers its radio link, so a save state
// has to hold the other end of it. Written for the engine's adaptation of
// Dolphin's transport, which this file includes unchanged.
#include <algorithm>
#include <array>
#include <bit>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>
#define private public
#define protected public
#include "Transport.cpp"
#undef private
#undef protected
#include "state.h"
namespace {
struct Writer {
    static constexpr bool reading=false;std::vector<u8> bytes;
    template<class T> void pod(T& v){static_assert(std::is_trivially_copyable_v<T>);raw(&v,sizeof v);}
    void raw(void* p,size_t n){const auto* b=static_cast<const u8*>(p);bytes.insert(bytes.end(),b,b+n);}
};
struct Loader {
    static constexpr bool reading=true;const u8* at;const u8* end;
    template<class T> void pod(T& v){static_assert(std::is_trivially_copyable_v<T>);raw(&v,sizeof v);}
    void raw(void* p,size_t n){if(size_t(end-at)<n)throw std::runtime_error("short Bluetooth state");std::memcpy(p,at,n);at+=n;}
};
template<class S> void count(S& s,u32& n,u32 limit){s.pod(n);if(n>limit)throw std::runtime_error("bad Bluetooth state");}
template<class S> void bytes(S& s,std::vector<u8>& v){u32 n=u32(v.size());count(s,n,65536);if(S::reading)v.resize(n);if(n)s.raw(v.data(),n);}
template<class S,class K,class V,class F> void table(S& s,std::map<K,V>& m,F value) {
    u32 n=u32(m.size());count(s,n,4096);
    if constexpr(S::reading){m.clear();while(n--){K k{};s.pod(k);V v{};value(v);m.emplace(k,std::move(v));}}
    else for(auto& [k,v]:m){K key=k;s.pod(key);value(v);}
}
template<class S,class T> void queue(S& s,std::deque<T>& q) {
    u32 n=u32(q.size());count(s,n,4096);
    if constexpr(S::reading){q.clear();while(n--){q.emplace_back();s.pod(q.back());}}
    else for(auto& v:q)s.pod(v);
}
template<class S> void remote(S& s,WiimoteCommon::NativeRemote& r) {
    s.pod(r.device_index);s.pod(r.input);s.pod(r.state);s.pod(r.eeprom);s.pod(r.camera);s.pod(r.speaker_registers);s.pod(r.extension);
    s.pod(r.extension_key);s.pod(r.extension_key_dirty);s.pod(r.extension_attached);s.pod(r.read_address);s.pod(r.read_size);s.pod(r.last_buttons);
    s.pod(r.read_space);s.pod(r.read_slave);s.pod(r.mode);s.pod(r.leds);s.pod(r.continuous);s.pod(r.first_report);s.pod(r.ir);s.pod(r.ir_clock);
    s.pod(r.speaker);s.pod(r.mute);s.pod(r.rumble);
}
template<class S,class M> void endpoint(S& s,std::unique_ptr<M>& e,IOS::HLE::EmulationKernel& kernel) {
    bool there=e!=nullptr;s.pod(there);
    if(!there){e.reset();return;}
    if constexpr(S::reading)e=std::make_unique<M>(kernel,IOS::HLE::Request{},0,0);
    s.pod(e->ios_request.address);s.pod(e->data_address);s.pod(e->length);s.pod(e->endpoint);
}
template<class S> void device(S& s,IOS::HLE::BluetoothEmuDevice& d) {
    table(s,d.controller_config,[&](auto& v){bytes(s,v);});
    table(s,d.link_settings,[&](auto& v){s.pod(v);});
    table(s,d.stored_keys,[&](auto& v){s.pod(v);});
    queue(s,d.m_kernel.completions);
    for(auto& source:d.input_sources) {
        bool there=source!=nullptr;s.pod(there);
        if(there){if(!source)source=std::make_unique<WiimoteCommon::NativeRemote>();remote(s,*source);}
    }
    for(unsigned n=0;n<d.m_wiimotes.size();++n) {
        auto& w=*d.m_wiimotes[n];
        s.pod(w.m_pairing);s.pod(w.m_baseband_state);s.pod(w.m_hid_state);s.pod(w.m_class);s.pod(w.m_features);s.pod(w.m_lmp_version);
        s.pod(w.m_lmp_subversion);s.pod(w.m_link_key);s.pod(w.m_has_link_key);s.pod(w.m_connection_request_counter);
        table(s,w.m_channels,[&](auto& v){s.pod(v);});
        bool source=w.m_hid_source!=nullptr;s.pod(source);
        if constexpr(S::reading) {
            // As SetSource, without the connection steps: the link is restored as it was.
            if(source && (n>=d.input_sources.size() || !d.input_sources[n]))throw std::runtime_error("Bluetooth state without its Remote");
            w.m_hid_source=source?d.input_sources[n].get():nullptr;
            if(source)w.m_hid_source->SetInterruptCallback(std::bind_front(&IOS::HLE::WiimoteDevice::InterruptDataInputCallback,&w));
        }
    }
    s.pod(d.m_scan_enable);endpoint(s,d.m_hci_endpoint,d.m_kernel);endpoint(s,d.m_acl_endpoint,d.m_kernel);
    queue(s,d.m_event_queue);queue(s,d.m_acl_pool.m_queue);
    s.pod(d.m_packet_count);s.pod(d.m_last_ticks);s.pod(d.m_report_start);s.pod(d.m_pair_remote);s.pod(d.m_pair_sync_sent);s.pod(d.m_input_pairing);
}
}
extern "C" bool eote_bluetooth_save(WiiBluetooth* bt,uint8_t** data,size_t* size) {
    try {
        Writer w;device(w,bt->device);auto* p=static_cast<u8*>(std::malloc(w.bytes.size()));if(!p)return false;
        std::memcpy(p,w.bytes.data(),w.bytes.size());*data=p;*size=w.bytes.size();return true;
    }catch(const std::exception& e){std::fprintf(stderr,"[state] %s\n",e.what());return false;}
}
extern "C" bool eote_bluetooth_load(WiiBluetooth* bt,const uint8_t* data,size_t size) {
    try{Loader l{data,data+size};device(l,bt->device);return l.at==l.end;}
    catch(const std::exception& e){std::fprintf(stderr,"[state] %s\n",e.what());return false;}
}
