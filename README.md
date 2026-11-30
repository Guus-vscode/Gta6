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
| **Rechtermuis** | richten (sluipschuttersgeweer: richtkijker) |
| **Linkermuis** | schieten / slaan / granaat gooien |
| **R** | herladen |
| **Tab (vasthouden)** | wapenwiel (slow motion) · **1 - 9** / muiswiel: wapen kiezen |
| **F4** | wisselen tussen Dani en Teo (buiten missies) |
| **V** | camera dichtbij / veraf / eerste persoon |

| Auto, motor & boot | |
|---|---|
| **W / S** | gas / remmen en achteruit |
| **A / D** | sturen |
| **Spatie** | handrem (driften!) |
| **Rechtermuis + linkermuis** | schieten uit het raam (pistool / SMG) |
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

**Algemeen:** **M** kaart · **P** telefoon (voertuig spawnen, tijd, weer, teleporteren) · **Esc** menu met kaart, verhaal,
statistieken en instellingen · **F1** besturing · **F11** volledig scherm · **F3** FPS. Een Xbox-controller werkt ook.

---

## Wat zit erin

- **Verhaal "Last Resort"**: de neven Dani Marlowe en Teo Calder hebben zeven dagen om het strandcafé van tante Lou te redden
  van projectontwikkelaar Victor Kane. Negen missies met tussenfilmpjes en ondertitels: een auto stelen, een vuurgevecht bij
  Lou's Shack, een helikopterklus op de berg, een achtervolging, een speedbootrace, een bouwplaats opblazen, een nachtelijke
  inval, een parachutesprong en een finale met een helikopterachtervolging. Je speelt met allebei (wisselen met **F4**).
- **Wapens**: vuisten, honkbalknuppel, pistool, SMG, shotgun, geweer, sluipschuttersgeweer, raketwerper en granaten, met
  munitie, herladen, terugslag en een wapenwiel. Wapens, gezondheid en pantser liggen verspreid over het eiland.
- **Vijanden die terugvechten**: bendeleden die bewaken, gealarmeerd raken en dekking zoeken, en politie die uit de auto stapt.
- **Reputatie**: wat je doet bepaalt je titel, van *Saint* en *Good Boy/Girl* tot *Criminal*, *Psychotic* en *Irredeemable*.
- **Een levend eiland**: zonnebaders op handdoeken, zwemmers, volleybal op het strand, kantoormensen met koffie in downtown,
  havenwerkers met helmen, joggers, reizigers met koffers, feestgangers 's nachts. Voetgangers lopen over de stoep en steken
  over bij het zebrapad als het licht op groen springt, auto's stoppen voor ze.
- **Straatleven**: winkels met gestreepte luifels en neonletters, caféterrasjes waar mensen koffie drinken, kletsen en op hun
  telefoon kijken, en bushokjes waar mensen wachten. Stadsbussen rijden vaste lijnen, stoppen bij de haltes en laten mensen
  in- en uitstappen. Als het gaat regenen gaan de paraplu's open, lopen mensen sneller en raken strand en bankjes leeg.
  Hondenuitlaters met hun hond aan de lijn, ouderen met een wandelstok, en voorbijgangers die even op een terras of bankje
  gaan zitten. Mensen kijken je na als je langsloopt. 's Avonds branden kaarsjes en lichtslingers op de terrassen.
  Auto's en bussen gebruiken hun richtingaanwijzers.
- **Kleding**: drie Sunset Threads-winkels met shirts, jasjes, hoodies, bloemenhemden, pakken, broeken, schoenen, petten,
  zonnebrillen en kapsels.
- **Een eiland van 4 × 4 km**: downtown met wolkenkrabbers, een strandboulevard met art-deco hotels en neon, buitenwijken,
  een haven, een vliegveld, een berg met observatorium, mangrovemoeras, een vuurtoren en een pier met reuzenrad.
- **Voertuigen**: auto's met vering, bandengrip, driften en schade, een muscle car, een cabrio, een supercar, een motor die
  de bocht in helt, een stadsbus, vliegtuigen, een straaljager, helikopters en speedboten op echte golven.
- **Politie** met 5 sterren, getuigen die de politie bellen, achtervolgingen, een helikopter met zoeklicht en arrestaties.
- **Menu's**: een pauzemenu met tabbladen (kaart, verhaal, statistieken, instellingen, spel) en ongeveer 50 instellingen
  voor beeld, graphics, geluid, besturing, camera, gameplay en HUD. Een draaiende minimap met GPS-route.
- **Dag en nacht, weer** (wolken, regen met natte reflecterende wegen, onweer), **radio** met drie zenders die live muziek
  genereren, en atmosferische graphics die op elke GPU met OpenGL 3.3 draaien.
- **Activiteiten**: 6 races, stunt jumps met slow-motion, taxiritten en 40 verstopte *neon palms*.

Je voortgang wordt automatisch opgeslagen in `%APPDATA%\NeonPalms` (Mac: `~/Library/Application Support/NeonPalms`).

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
