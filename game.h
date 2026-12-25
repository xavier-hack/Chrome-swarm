// CHROME SWARM - portable game logic (no Arduino calls in here)
#pragma once
#include <stdint.h>
#include <stddef.h>

struct Input {
  int turn;     // encoder detents since last frame (+ = clockwise)
  bool press;   // knob clicked
  bool back;    // side button tapped
  bool hold;    // side button held
};

// provided by the platform layer
void plat_save(const void* data, size_t len);
bool plat_load(void* data, size_t len);

void gameInit(uint32_t seed);
void gameUpdate(float dt, const Input& in);
void gameDraw();
