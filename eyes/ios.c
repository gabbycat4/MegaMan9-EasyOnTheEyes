/* SPDX-License-Identifier: GPL-3.0-or-later
 * The engine's Wii services, with one question more: is nothing under way? */
#include "src/ios.c"
#include "state.h"
bool eote_ios_rest(const WiiIosNative* ios) {
    if(ios->phase || ios->launch_pending || ios->di_waiting)return false;
    lock_requests();
    const IpcRequests* q=find_requests(ios);bool rest=!q || !q->count;
    for(unsigned n=0;q && n<24;++n)if(q->keyboards[n])rest=false;
    unlock_requests();
    return rest;
}
