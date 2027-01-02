// SPDX-License-Identifier: GPL-3.0-or-later
// The engine's Wii files, with one question more: which are open?
#include "src/fs.cpp"
#include "state.h"
extern "C" unsigned eote_fs_open(const WiiFs* files) {
    if(!files)return 0;
    unsigned open=files->content_handles?1u:0u;
    for(const auto& file:files->file_contexts)if(file.valid)++open;
    return open;
}
