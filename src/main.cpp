// =====================================================================
//  NEON PALMS - main.cpp  (unity build: this is the only file to compile)
//
//  Build examples:
//    zig c++ -O2 src/main.cpp -o neonpalms.exe -target x86_64-windows-gnu -lgdi32 -luser32 -lwinmm
//    g++ -O2 src/main.cpp -o neonpalms -ldl -lpthread
// =====================================================================
#include "base.h"
#include "platform.h"
#if defined(_WIN32)
#include "platform_win32.cpp"
#elif defined(__APPLE__)
#include "platform_macos.cpp"
#else
#include "platform_linux.cpp"
#endif
#include "gl.h"
#include "render_core.cpp"
#include "shaders.cpp"
#include "sky.cpp"
#include "world.cpp"
#include "meshes.cpp"
#include "render_world.cpp"
#include "renderer.cpp"
#include "physics.cpp"
#include "particles.cpp"
#include "vehicles.cpp"
#include "assets.cpp"
#include "people.cpp"
#include "ai.cpp"
#include "audio.cpp"
#include "ui.cpp"
#include "updater.cpp"
#include "game_state.cpp"
#include "player.cpp"
#include "combat.cpp"
#include "crowd.cpp"
#include "world_sim.cpp"
#include "activities.cpp"
#include "hud.cpp"
#include "menus.cpp"
#include "story.cpp"
#include "shops.cpp"
#include "radar.cpp"
#include "game.cpp"
