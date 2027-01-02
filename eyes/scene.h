/* SPDX-License-Identifier: GPL-3.0-or-later
 * Easy on the Eyes: one game step as layers and sprites, with where each was a
 * step ago. Made by the game side, drawn several times by the graphics side. */
#ifndef EOTE_SCENE_H
#define EOTE_SCENE_H
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
#define EOTE_ATLAS_WIDTH 1024u
#define EOTE_ATLAS_ROWS 2048u
enum { EOTE_FIXED=0,   /* x + (1-phase)*dx on the screen */
       EOTE_WORLD=1,   /* stands in the world: moves only with the camera */
       EOTE_MOVER=2 }; /* moves in the world and with the camera */
typedef struct {
    float x,y,dx,dy;       /* now, and the way back to the step before */
    int16_t ix,iy;         /* where the original picture has it: whole pixels */
    uint16_t u,v,w,h;      /* in the atlas */
    uint8_t kind,clip,pad[2];  /* clip: 0 none, 1 the room, 2 the room below while rooms slide */
    uint32_t owner;        /* the game's object, for the log */
} EoteQuad;
typedef struct {
    uint32_t serial,width,height;
    uint32_t backdrop,tint;
    float camera_x,camera_y,camera_dx,camera_dy;   /* relative to a whole pixel */
    float clip0,clip1;                             /* room or canvas, in view pixels now */
    uint32_t clip_moves;
    float below;                                   /* first row of the room below, 0 = one room */
    float below0,below1;uint32_t below_moves;      /* its own edges */
    int32_t base_x,base_y;                         /* the whole pixel, for the log */
    float still,still_before;                      /* 1 = the camera stands still, for the softening */
    float bars[4][4];uint32_t bar_count;           /* energy bars: always sharp; x0 y0 x1 y1 in view pixels */
    const EoteQuad* quads;uint32_t count;
    const uint32_t* atlas;uint32_t atlas_rows;
} EoteScene;
/* Exported by the graphics library. */
typedef int (*EoteSceneSet)(const EoteScene*);     /* for the picture just bound */
typedef int (*EoteStepWait)(void);                 /* 1 = the screen gave the time */
#ifdef __cplusplus
}
#endif
#endif
