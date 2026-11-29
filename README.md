<p align="center"><img src="res/neonpalms.png" width="128" alt="NEON PALMS"></p>

# NEON PALMS 🌴

**Een zonnige open-wereld sandbox op het tropische eiland Isla Brava.**
Rijd, vlieg, vaar en zorg voor chaos in een stad vol palmbomen, neonlicht en zonsondergangen.

Geschreven in **C++** met een eigen engine (OpenGL 3.3), helemaal zonder externe libraries.
Alles is procedureel: de wereld, de modellen, de geluiden en zelfs de radiomuziek worden bij het opstarten gegenereerd.

> Dit is een origineel spel in het open-world genre. Het gebruikt geen namen, personages, kaarten of beelden van bestaande games.

---

## Spelen

### Windows
**Makkelijkst:** download het installatiescript
**[Installeer-NeonPalms.bat](https://github.com/Guus-vscode/Gta6/raw/HEAD/Installeer-NeonPalms.bat)**
(Opslaan als `.bat`) en dubbelklik erop. Het script installeert het spel in `%LOCALAPPDATA%\NeonPalms`,
kijkt op GitHub of er een nieuwere versie is, controleert de download, maakt een snelkoppeling op het
bureaublad en start het spel. Je kunt het altijd opnieuw draaien om bij te werken.

**Of direct:** **[NeonPalms.exe](https://github.com/Guus-vscode/Gta6/raw/HEAD/bin/NeonPalms.exe)**:
deze link geeft altijd de nieuwste versie. Je hoeft **niets te installeren**: geen Java, geen .NET,
geen runtime. Het spel is één `.exe` van minder dan 1 MB.

> Windows kan de eerste keer "Windows heeft uw pc beschermd" tonen, omdat het bestand niet digitaal ondertekend is.
> Klik dan op **Meer info → Toch uitvoeren**.

### macOS (Apple silicon en Intel)
Download **[Installeer-NeonPalms-mac.command](https://github.com/Guus-vscode/Gta6/raw/HEAD/Installeer-NeonPalms-mac.command)**
en start het in Terminal met `bash ~/Downloads/Installeer-NeonPalms-mac.command`. Het script kiest zelf de juiste
versie voor jouw Mac, zet **NEON PALMS.app** in `~/Applications` en start het spel.
Op een Mac is **Cmd+F** volledig scherm en **Cmd+Q** afsluiten (F-toetsen werken met de **fn**-toets).

> De Mac-versie is gebouwd en ondertekend (ad-hoc), maar kon tijdens het maken niet op een echte Mac getest worden.

### Linux
`bin/neonpalms-linux` (x86-64 met X11 of XWayland).

### Automatische updates

Net als een game-launcher kijkt het spel bij elke start op GitHub of er een nieuwere versie is
(`bin/version.txt`). Is die er, dan downloadt het spel de nieuwe versie (je ziet de voortgang op het
titelscherm), controleert het bestand met een SHA-256-vingerafdruk, vervangt de oude versie en start
zichzelf opnieuw op. Je hoeft dus maar één keer te downloaden. Uitzetten of handmatig zoeken kan via
**Esc → Settings → Updates**.

### Zelf bouwen (de compiler komt automatisch mee)

| Systeem | Wat te doen |
|---|---|
| Windows | Dubbelklik **`build.bat`**. De eerste keer downloadt het script een draagbare C++-compiler (Zig, ±95 MB) naar de map `tools`. Daarna bouwt het `NeonPalms.exe` en start het spel. |
| Linux | `./build.sh`. Gebruikt g++/clang als die er zijn, anders downloadt het zelf de draagbare compiler. |

Er wordt niets in je systeem geïnstalleerd: de compiler blijft in de map `tools`. Gooi je die map weg, dan is hij weg.

---

## Besturing

| Te voet | |
|---|---|
| **WASD** | lopen |
| **Shift** | sprinten |
| **Spatie** | springen / parachute openen tijdens een val |
| **F** | in- en uitstappen (ook auto's stelen 😈) |
| **Rechtermuis** | richten met het pistool |
| **Linkermuis** | schieten / slaan |
| **E** | race starten bij een blauwe marker |
| **V** | camera dichtbij / veraf / eerste persoon |

| Auto & boot | |
|---|---|
| **W / S** | gas / remmen en achteruit |
| **A / D** | sturen |
| **Spatie** | handrem (driften!) |
| **H** | toeter · **G** sirene (politieauto) |
| **R** | radiozender wisselen / auto terug op zijn wielen zetten |
| **C** | achterom kijken |

| Helikopter | | Vliegtuig | |
|---|---|---|---|
| **W / S** | voorover / achterover kantelen | **Shift / Ctrl** | gas erbij / eraf |
| **A / D** | opzij rollen | **W / S** | neus omlaag / omhoog |
| **Q / E** | draaien | **A / D** | rollen |
| **Shift / Ctrl** | stijgen / dalen | **Q / E** | richtingsroer |
| **Linkermuis** | raketten | **Linkermuis** | raketten (straaljager) |

**Algemeen:** **M** kaart · **Tab** telefoon (voertuig spawnen, tijd, weer, teleporteren) · **Esc** pauzemenu en instellingen · **F1** besturing · **F11** volledig scherm · **F3** FPS.
Een Xbox-controller werkt ook.

---

## Wat zit erin

- **Een eiland van 4 × 4 km**: downtown met wolkenkrabbers, een strandboulevard met pastelkleurige art-deco hotels en neon, buitenwijken met zwembaden, een haven met kranen en containers, een vliegveld, een berg met slingerweg en observatorium, mangrovemoeras, een vuurtoreneiland en een pier met reuzenrad.
- **Auto's** met echte vering, bandengrip, gewichtsverplaatsing, driften en schade (rook, brand, explosies).
- **Vliegtuigen, een straaljager, helikopters en speedboten**. Boten dobberen op echte golven, vliegtuigen hebben lift, weerstand en overtrek.
- **Verkeer** dat rijstroken volgt, stopt voor stoplichten en bochten neemt. **Voetgangers** die rondlopen, dansen op het strand en wegrennen.
- **Politie** met een wanted-systeem van 5 sterren: achtervolgingen, rammende politieauto's, een helikopter met zoeklicht en arrestaties.
- **Dag en nacht**: de zon komt op boven zee, gaat onder achter de heuvels, en 's nachts gaan straatlantaarns, neon en ramen aan.
- **Weer**: wolken, regen met natte reflecterende wegen en onweer met bliksem.
- **Activiteiten**: 6 races (auto, boot, vliegtuig, helikopter), stunt jumps met slow-motion en 40 verstopte *neon palms*.
- **Radio** met drie zenders die live muziek genereren: synthwave, lo-fi en eurodance.
- **Graphics**: atmosferische lucht, Gerstner-golven met schuim, volumetrisch ogende wolken, schaduwen, bloom en ACES-tonemapping. Draait op elke GPU met OpenGL 3.3.

Je voortgang (geld, gevonden neon palms, records en instellingen) wordt automatisch opgeslagen in `%APPDATA%\NeonPalms`.

---

## Techniek

- Taal: **C++17**, gecompileerd als één unity build (`src/main.cpp`). Geen STL, geen exceptions, geen externe libraries.
- Platformlagen: Win32 + WGL + waveOut + XInput (`src/platform_win32.cpp`) en X11 + GLX + ALSA via `dlopen` (`src/platform_linux.cpp`).
- Renderer: OpenGL 3.3 core, HDR, twee cascades schaduwmaps, gedeelde atmosfeer-LUT voor lucht, mist, reflecties en ambient licht.
- Physics: eigen rigid-body engine op 120 Hz met raycast-ophanging voor wielen.
- Lettertype: Inter Bold, ingebakken als signed distance field (SIL Open Font License 1.1).

| Bestand | Inhoud |
|---|---|
| `world.cpp` | eilandgenerator: terrein, wegennet, gebouwen, bomen, props, colliders |
| `vehicles.cpp` | voertuigdefinities, modellen en physics voor auto, boot, heli en vliegtuig |
| `people.cpp` | mensenmodellen, animatie, voetgangers |
| `ai.cpp` | verkeer, stoplichten, politie |
| `shaders.cpp` | alle GLSL-shaders |
| `audio.cpp` | mixer, gesynthetiseerde effecten en de muziekgenerator |
| `activities.cpp` | races, stunts, verzamelobjecten, telefoonmenu |
