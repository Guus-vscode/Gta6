# NEON PALMS – notities voor Claude

Origineel GTA-achtig open-world spel op het fictieve eiland Isla Brava. Gebruik geen GTA-namen, -personages of -verhaal.
De hoofdpersonen zijn Dani Marlowe en Teo Calder. Daarnaast: tante Lou, Rook, Victor Kane (de schurk) en de Barracudas.
De gebruiker praat Nederlands via spraak-naar-tekst. Antwoord in het Nederlands en lees verhaspelde woorden welwillend.

## Code
- C++17 unity build: `src/main.cpp` includet alles. Geen STL, exceptions of RTTI, en geen externe libraries.
- Platformen: `platform_win32/linux/macos.cpp`. Renderer: OpenGL 3.3 (`renderer`, `render_world`, `shaders`).
- Belangrijkste bestanden: `world.cpp` (wereldgeneratie, props, winkelpuien, bushaltes), `crowd.cpp` (voetgangers, spots, honden, bussen in- en uitstappen), `people.cpp` (personagemodel en animatie), `ai.cpp` (verkeer en bus-AI), `vehicles.cpp`, `combat.cpp`, `story.cpp` (9 missies), `menus.cpp`, `radar.cpp`, `shops.cpp`, `updater.cpp`, `game.cpp` (main loop en testscenario's).
- Valkuilen:
  - Hoogstens 128 mesh-ids (`MAX_MESHES`).
  - `Look` zit in de savefile: grootte niet wijzigen zonder `SaveData`-versie op te hogen.
  - Windows-macro `near`: niet als variabelenaam gebruiken.
  - Instance-`params.w` bit 64 betekent "alleen lak kleuren" (voertuigen).

## Bouwen en testen
- Dev-build: `gcc -x c++ -std=c++17 -O2 -fno-exceptions -fno-rtti -fno-threadsafe-statics src/main.cpp -o neonpalms-dev -ldl -lpthread -lm`
- Tests (headless):
  1. Start Xvfb: `Xvfb :99 &`. Dit proces sterft soms en moet dan opnieuw gestart worden.
  2. Draai: `DISPLAY=:99 LIBGL_ALWAYS_SOFTWARE=1 ./neonpalms-dev --test <naam> --frames N --shot x.ppm --report x.rep --noaudio --res 640x360`
  3. Extra opties: `--area x,z`, `--time 14`, `--weather 2` en `--flag BUS|DOG|FAR`.
  4. Testnamen: `area`, `streetlife`, `mission1`, `mission2`, `m3`..`m9`, `garage`, `crossing`, enzovoort (zie `test_scenario` in `game.cpp`).
- Bot-tour: `tools/bots.sh ./neonpalms-dev 3` draait 34 bots en schrijft `bots/out/summary.txt` en `contact.png`. Software-rendering is traag: reken op ongeveer 1 uur.
- Gooi `bots/` niet leeg met `rm`; een safety-check blokkeert dat. Schrijf naar een nieuwe submap. `bots/` staat in `.gitignore`.

## Release (auto-updater)
- Haal Zig 0.16.0 op naar `tools/` (zie `build.sh`; de map is gitignored).
- Draai `ZIG=$PWD/tools/zig-x86_64-linux-0.16.0/zig sh tools/release.sh`. Dat:
  - hoogt `NP_BUILD` op in `src/version.h`;
  - bouwt `bin/` voor Windows, Linux, Mac arm64 en Mac x64;
  - schrijft `bin/version.txt` (grootte en sha256 per platform).
- Commit en push daarna. Het spel leest `https://raw.githubusercontent.com/Guus-vscode/Gta6/HEAD/bin/version.txt`.
- Installers: `Installeer-NeonPalms.bat` (Windows) en `Installeer-NeonPalms-mac.command`.

## Stand (build 5, v0.3)
- Alle 9 missies slagen met de playthrough-bots, en de bot-tour haalt 34/34 PASS.
- Nieuw in build 5: luifels, caféterrassen, bushaltes en stadsbussen, honden, ouderen, regengedrag en richtingaanwijzers.
- Niet getest: Wine crasht in de container, dus de Windows-build is alleen gecompileerd. De Mac-builds zijn nooit op echte hardware getest.
- Mogelijke volgende stappen:
  - bussen slaan rechtsaf krap af en kunnen dan palen raken;
  - geparkeerde auto's langs de stoep (geen ruimte: rijbaan = `lanes*3.4+0.6`);
  - meer interieurs en animaties.
- Werk op branch `claude/relaxed-mendel-7uwztl`. Maak geen PR tenzij erom gevraagd wordt.
