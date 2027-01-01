// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <memory>
struct SDL_Window;
namespace aurora::webgpu { struct TextureWithSampler; }
namespace eote {
struct Picture;                                   // a scene, copied for the render worker
bool enabled();                                   // EOTE=0 gives the author's way back
void attach(std::shared_ptr<const Picture>);      // machine thread: to the picture just bound (gpu_bridge.cpp)
void submitted(SDL_Window*);                      // machine thread: a picture goes to the worker
// Render worker: what the next present shows, and what it replaces.
void select(std::shared_ptr<const Picture>,const aurora::webgpu::TextureWithSampler* instead_of);
}
