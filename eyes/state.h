/* SPDX-License-Identifier: GPL-3.0-or-later
 * Easy on the Eyes: save states. */
#ifndef EOTE_STATE_H
#define EOTE_STATE_H
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
struct WiiBluetooth;struct WiiFs;
/* eyes/ios.c, fs.cpp, bluetooth.cpp: questions to the engine's private parts. */
unsigned eote_fs_open(const struct WiiFs*);
bool eote_bluetooth_save(struct WiiBluetooth*,uint8_t** bytes,size_t* size);   /* free() the bytes */
bool eote_bluetooth_load(struct WiiBluetooth*,const uint8_t* bytes,size_t size);
/* src/mm9_renderer_hook.c, src/mm9_mods.c, eyes/scene.inc */
bool eote_renderer_rest(void);
void eote_renderer_loaded(void);
void eote_scene_loaded(void);
int eote_tv(void);                                                             /* 0 monitor, 1 TV, 2 TV fill */
void eote_scene_shake(int on);
void eote_scene_camera(int steps);                                              /* 1 as the game, 4, 8 */
size_t eote_mods_state(void* bytes,size_t size,bool load);                       /* 0 = not now */
#ifdef WIILLR_IOS_H
bool eote_ios_rest(const WiiIosNative*);
#endif
#ifdef WIILLR_GX_H
/* eyes/state.cpp: called by eyes/gx.c between two parts of the game's work.
 * show presents the last picture once more; false ends the game. */
bool eote_states_tick(WiiGx*,bool (*show)(WiiGx*));
bool eote_states_hold(void);  /* buttons used in the panel stay in the panel */
void* eote_library_symbol(WiiGx*,const char*);  /* eyes/gx.c */
#endif
#ifdef __cplusplus
}
#endif
#endif
