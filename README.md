# Empire Wars

A single-player 2D real-time strategy game in C++17 and SDL2. You command the **Fire Empire** (red) or the **Water Empire** (blue). The computer commands the other one.

The world is split into **16 regions**. Each region has a castle and a **Lord** who rules it. Each empire also has an **Emperor** in its capital, the biggest castle. At the start each empire owns exactly 8 regions, exactly 50% of the land, scattered at random. You win by either:

* **killing the enemy Emperor**, or
* **owning 100% of the tiles**.

If your own Emperor dies, you lose.

**Kill a region's Lord and the whole region falls to the other side.**

## Build and run

Requires a C++17 compiler, CMake 3.16+ and SDL2 development files (`sudo apt install libsdl2-dev` on Ubuntu). No other libraries are needed. The font and all graphics are generated in code.

```
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j
./build/EmpireWars
```

Press `F` or `F11` for fullscreen. The map and HUD resize to any window size. Sound uses SDL's audio output; if no audio device is found the game simply runs silent.

## How to play

Gold comes from the tiles you control and goes into one shared treasury. Spend it on units at any of your castles. Each castle has its own training queue (up to 5 units), its own stance and its own rally point. Units follow the orders of the castle they came from.

* The **Emperor's castle** trains all units, two at a time, and is the only place that can build Titans.
* **Lord castles** train Flame Blades/Archers/Mages one at a time.
* Units fighting next to their own castle take less damage (25% in a Lord castle, 35% in the capital), as long as their empire still holds at least half of the region's tiles.
* Standing on enemy tiles slowly converts them, which steals that income and weakens the region. Only killing the Lord flips the whole region.
* A fallen Lord is replaced by the conqueror's weak governor (60% health). The conquered castle cannot recruit for 12 seconds and its old garrison joins the loser's capital army.

### Controls

| Input | Action |
|---|---|
| Left-click a castle, `Tab` / `Shift+Tab` | Select one of your castles (recruiting and castle orders apply to it) |
| `Z` `X` `C` `V` or click | Train a unit at the selected castle |
| **Drag with the left button** | Box-select your units. `Shift` adds to the selection |
| Click a unit, double-click a unit | Select it / every unit of that type on screen |
| `Ctrl+A` | Select your whole army |
| `Ctrl+1`..`9` | Save the selection as a control group (`Shift+1`..`9` adds to it) |
| `1`..`9` | Select a control group. Press it twice to centre the camera on it |
| Right-click the ground | Move the selected units there. Without a selection: rally point for the selected castle (`Shift`: all castles) |
| Right-click an enemy unit | Attack it |
| Right-click an enemy castle | Attack that castle and its Lord (with no units selected: the castle's army assaults it) |
| `A`, then left-click | Attack-move: walk there and fight whatever is met on the way |
| `S` | Stop and hold position |
| `R` | Release the selected units back to their castle's orders |
| `Q` Capture, `W` Assault, `E` Defend | Order for the selected units, or for the selected castle's army if no units are selected. `Shift`: all castles |
| `Space` | Emperor power (30 s cooldown) |
| Arrow keys, middle-drag, screen edge (fullscreen) | Move the camera |
| Mouse wheel, `PageUp` / `PageDown` | Zoom |
| Click or drag on the minimap | Jump the camera. Right-click it to give an order there |
| `Home` | Centre on the capital |
| `P` | Pause |
| `Esc` | Cancel attack-move, otherwise the pause menu (Resume, Settings, Quit to menu) |
| `M` | Mute / unmute all sound |
| Click an alert banner or an entry in the event list | Jump the camera to where it happened |
| `+` / `-` | Game speed x1, x2, x4 |
| `F` / `F11` / `Alt+Enter` | Fullscreen |

Units you give a direct order stop following their castle until they finish it (a Move or Attack-move ends with the unit holding its position) or you press `R`. Selected units show a green ring, and a dashed line to their destination.

Menu: arrow keys or `1`/`2` choose the empire, up/down changes difficulty, `Enter` starts. You can also click.

## Region specialties

Every empire gets the same set of specialties on its seven non-capital regions, only the positions differ. A specialty works for whoever holds the region (and still holds most of its land), so capturing one moves the bonus to the conqueror.

| Specialty | Effect |
|---|---|
| Gold Mine (two per empire) | +1.6 gold per second |
| Barracks | Trains two units at a time, 30% faster |
| Fortress | Stronger walls (units beside it take 40% less damage instead of 25%), Lord has +35% health and heals faster |
| Shrine | Emperor power recharges 4 seconds faster (minimum 14 s) |
| Forge | All your units deal +8% damage (two Forges: +16%) |
| Harbor | Army limit +10 |

Each region shows its specialty as a small scene beside the castle and an icon next to its name. Hover a castle for details.

## Terrain

The world has rivers, mountain ridges and bridges. There is no pathfinding and terrain never blocks anything: units simply move at different speeds, and they steer a little towards faster ground, so bridges, fords and mountain passes become the natural routes.

| Ground | Speed | Other |
|---|---|---|
| Plains | normal | |
| River | -55% | units take 10% more damage |
| Ford | -20% | shallow crossing |
| Bridge | +10% | road |
| Mountain | -45% | units take 20% less damage and shoot 15% farther |

## Graphics and sound

Everything is generated in code. There are no image or sound files.

* **Units** are small animated characters with walking, weapon swings, death animations and scorch or wet marks where they fall. They simplify when the camera is far away.
* **Terrain** is a calm, desaturated clay (Fire) and slate (Water) ground. Territory shows as a smooth double-line frontier (ember orange on the Fire side, sky blue on the Water side) with a faint hairline between regions. Rivers, bridges, fords and mountains are smooth vector shapes in one drawing style (dark outline, flat two-tone faces, light from the top left, soft shadow to the bottom right). Scenery is sparse and appears only when zoomed in.
* **Lighting**: a slow day/night cycle (7 minutes) tints the world while torches, windows, fireballs and mages light their surroundings.
* **Castles** show damage (cracked walls, burning towers) when their Lord is hurt, and lower and raise a banner in the new colours when a region is captured.
* **Effects**: Inferno and Tidal Surge shock waves, Titan slams, screen shake on big impacts, a short cinematic when an Emperor falls.
* **Sound**: 29 synthesised effects (positional, so they pan and fade with the camera), ambience that follows the ground under the camera, and adaptive music with separate themes for Fire, Water and the menu. The music grows from calm to a full battle score as fighting intensifies and ducks under big events.
* **UI**: icons, alert banners, a clickable event list, a pause menu and a settings screen. The main menu shows a live computer-vs-computer battle.

Settings (`Esc` in game, or the Settings button in the menu) are saved to `~/.config/EmpireWars/settings.ini`: master, effects, music and ambience volume, screen shake, floating damage numbers, day/night cycle and graphics quality (low, medium, high).

## The two empires

| | Fire Empire | Water Empire |
|---|---|---|
| Style | High damage, burning, fragile | Tough, slowing, healing |
| Melee | Flame Blade (50g, 3s) | Tide Guard (50g, 3s) |
| Ranged | Ember Archer (70g, 4s), flaming arrows | Frost Archer (70g, 4s), slows targets |
| Magic | Pyromancer (120g, 6s), area fireball | Tide Priest (110g, 6s), heals allies |
| Heavy | Magma Titan (220g, 10s), ground slam | Kraken Guard (220g, 10s), slowing sweep |
| Emperor | 1500 HP, strong ranged attack | 1700 HP, regenerates |
| Lord | 720 HP, strong ranged attack | 740 HP, slowing attack |
| Emperor power | **Inferno**: 90 damage and burning to all enemies nearby | **Tidal Surge**: damages and slows enemies, heals your army |

Burning deals 4 damage per second. Slowed units move at 55% speed. Each empire can field up to 90 units (plus 10 per Harbor), counting those in training.

## Difficulty

The AI always plays by the same rules. Difficulty changes its reaction speed, how readily it attacks, and its income (Easy 0.8x, Normal 1x, Hard 1.25x). The AI picks the castle that recruits each unit, chooses an enemy castle to campaign against (valuing specialties), and defends castles that come under threat.

## Command line

```
./build/EmpireWars --empire water --difficulty hard   # skip the menu
./build/EmpireWars --fullscreen                        # start in fullscreen
./build/EmpireWars --autoplay                          # watch AI vs AI
./build/EmpireWars --simulate 200                      # headless balance test
./build/EmpireWars --simulate 20 --verbose --seed 100
./build/EmpireWars --selftest                          # drive the input handlers and mixer with synthetic events
./build/EmpireWars --export-audio out/                 # write every sound and music loop as WAV, with level statistics
./build/EmpireWars --no-audio                          # run without sound
SDL_VIDEODRIVER=dummy ./build/EmpireWars --screenshot shot.bmp --at 120 --seed 7 --size 1920x1080 --zoom 0
```

`--screenshot` also accepts `--zoom Z` (0 shows the whole world), `--focus REGION`, `--cast` (both Emperors use their power), `--demo-squad` (select the army and give it an order) and `--overlay pause|settings`. `EW_FPS=1` prints the frame rate and `EW_SPEED=4` starts the game at 4x speed. If your desktop stalls vsync (a window that is covered can block for a second), the game switches to its own 90 Hz frame pacing. Test and screenshot modes never read or write your settings file.

## Balance

`--simulate` runs AI-vs-AI games without graphics. Over 480 Normal games at the real 60 Hz step the empires were even (Fire 221 wins, Water 259), no game was unfinished, and games averaged about 9 minutes. Every game ends with an Emperor kill. A Barracks that made units cheaper swung the game to 86% for Fire, so it trains faster instead. Removing any single specialty keeps the split between 42% and 56%.

## Source layout

* `src/Config.hpp`: constants, unit stat table, math helpers
* `src/Game.*`: the simulation (regions, castles, Lords, units, combat, capture, economy, win conditions). It has no SDL dependency and reports what happens through an event list that the audio and visual code read.
* `src/AI.*`: the computer opponent
* `src/Settings.*`: saved user settings
* `src/Audio.*`: sound synthesis, mixer, ambience and the adaptive music sequencer
* `src/Renderer.*`: camera, drawing primitives, blending and reactions to game events
* `src/RenderWorld.cpp`: terrain, castles, decals, lighting and effects
* `src/RenderUnits.cpp`: unit art and projectiles
* `src/RenderUI.cpp`: HUD, minimap, menus, settings and pause screens
* `src/FontData.hpp`: the old pixel font, kept only as a fallback
* `src/FontTTF.cpp`, `src/stb_truetype.h`: the embedded Rajdhani font and the public-domain TrueType rasteriser (see Credits)
* `src/main.cpp`: window, input, game loop and command-line modes

## Look and feel (v5)

The v5 pass is cosmetic only. A 40-seed simulation fingerprint matches v4 exactly.

What the research said, and what changed:

* Readability beats richness. Strategy games keep terrain quieter than units, so the ground is now mid-dark and desaturated, and saturation is kept for units, castles, borders and the HUD.
* Saturated red next to saturated blue vibrates (chromostereopsis). The territory colours are now muted clay and slate, and the team accents are ember orange and sky blue (close to the Okabe-Ito colour-blind-safe pair).
* Borders are one smooth line, not several competing layers.
* Detail depends on zoom. Scenery, region lines and floating embers fade out when zoomed out. Castle names sit on dark plates with the specialty icon so they read over any ground.
* Every unit has a team-colour base ring.
* One font. The pixel font is replaced by Rajdhani (anti-aliased, proportional).

Measured on seed 5 at 1600x900 (tools/look_metrics.py), before and after, mid zoom:

| | v4 | v5 |
|---|---|---|
| edge density | 15.1 | 9.2 |
| high-frequency noise | 11.2 | 5.1 |
| vivid-pixel share | 37.5% | 0.3% |
| lightness difference between team grounds | 11 | 16 |
| team ground colour difference (dE) | 66 | 44 |
| colour-blind dE (protan / deutan / tritan) | 54 / 65 / 71 | 38 / 45 / 46 |

The colour difference between the team grounds is lower than in v4 on purpose. The teams now separate by lightness and by the orange and cyan border lines instead of by loud red against blue.

## Credits

* Rajdhani SemiBold by Indian Type Foundry, SIL Open Font License 1.1 (`third_party/Rajdhani-OFL.txt`).
* `stb_truetype.h` by Sean Barrett, public domain.
