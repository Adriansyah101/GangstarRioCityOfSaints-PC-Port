# Gangstar Rio: City of Saints · PC Port

<p align="center">
  <a href="https://github.com/Adriansyah101/GangstarRioCityOfSaints-PC-Port/releases/latest"><img src="https://img.shields.io/github/v/release/Adriansyah101/GangstarRioCityOfSaints-PC-Port" alt="Latest release"></a>
  <a href="LICENSE"><img src="https://img.shields.io/github/license/Adriansyah101/GangstarRioCityOfSaints-PC-Port" alt="License: MIT"></a>
  <img src="https://img.shields.io/badge/platform-Windows-blue" alt="Platform: Windows">
  <img src="https://img.shields.io/badge/CPU-x86%20(Intel%20%2F%20AMD)-blue" alt="CPU: x86 (Intel or AMD)">
  <a href="https://github.com/Adriansyah101/GangstarRioCityOfSaints-PC-Port/releases"><img src="https://img.shields.io/github/downloads/Adriansyah101/GangstarRioCityOfSaints-PC-Port/total" alt="Downloads"></a>
</p>

<p align="center">
  <a href="#features">Features</a> •
  <a href="#system-requirements">Requirements</a> •
  <a href="#setup-instructions-for-players">How to install</a> •
  <a href="#controls">Controls</a> •
  <a href="#settings">Settings</a> •
  <a href="#updates">Updates</a> •
  <a href="#troubleshooting">Troubleshooting</a> •
  <a href="#known-issues">Known Issues</a> •
  <a href="#privacy">Privacy</a> •
  <a href="#build-instructions-for-developers">How to compile</a> •
  <a href="#contributing">Contributing</a> •
  <a href="#credits">Credits</a> •
  <a href="#license">License</a>
</p>

Gangstar Rio: City of Saints is a 2011 open-world action game by Gameloft for the iPhone and iPad. It is set in Rio de
Janeiro and played on foot, by car, motorbike and boat, and in the air, with story and side missions.

This repository contains a Windows port of **the iOS release of the game, version 1.4.11**, for PCs with an **x86
processor (Intel or AMD)**. The game's 32-bit ARMv7 code is translated to C ahead of time, compiled for x86 and linked
with a host that replaces the iOS libraries it imports with SDL3 and desktop OpenGL. There is no CPU emulation at run
time. The port runs the `gangstar3.app` bundle from your own copy of the game, and never changes it.

## Features

Each option can be changed in the game under **OPTIONS**, or by its key in `gangstar3.ini`:

| Feature | Option | Default |
|---|---|---|
| Keyboard, mouse and Xbox / PlayStation pads, every key and button rebindable | OPTIONS > CONTROLS | on |
| On-screen prompts that name the keys and buttons you use | - | on |
| Window, borderless or exclusive full screen, at any resolution | `DISPLAY_MODE` | window |
| Frame rate from 30 to 240 fps, or unlimited | `FPS_CAP` | 60 fps |
| VSync that also holds a cap below the refresh rate | `VSYNC` | on |
| Anti-aliasing: MSAA, FXAA under the HUD, smooth cut-out edges | `MSAA_SAMPLES` `POST_AA` `ALPHA_TO_COVERAGE` | 4x, on, on |
| Sharper textures at a distance | `ANISOTROPIC_FILTERING` | 16x |
| Ambient occlusion and bloom | `AMBIENT_OCCLUSION` `BLOOM` | on |
| Reflections on the sea and on car paint | `REFLECTION_QUALITY` `WATER_REFLECTIONS` `VEHICLE_REFLECTIONS` | HIGH, on, on |
| Shadows that follow the sun and the moon | `DYNAMIC_SHADOWS` `SHADOW_QUALITY` | on, HIGH |
| Sun and moon drawn as discs with a glow | `SUN_MOON` | on |
| A far plane twice as far, with more traffic and people | `ENHANCED_FAR_PLANE` | on |
| Time of day: dawn, day, dusk or night; a random time on CONTINUE | `TIME_OF_DAY` `RANDOM_TIME_OF_DAY` | the game's clock, on |
| Your own songs and playlists on the car radio | OPTIONS > SOUND | None |
| Touch controls hidden, small tutorial tips that close by themselves | `HIDE_TOUCH_HUD` `TUTORIAL_AUTO_CLOSE` | on |
| Release check at start, installed from the main menu | - | on |

The notes of each version are on the [**Releases**](https://github.com/Adriansyah101/GangstarRioCityOfSaints-PC-Port/releases) page.

## Disclaimer

**Gangstar Rio: City of Saints** is a trademark of Gameloft, and the game and its assets are the property of their
respective owners. This is a fan project. It is not official, and Gameloft has not made, approved or supported it.

The authors of this work do not promote or condone piracy in any way. The game is not included, and to use this
software you need your own legally obtained copy of the iOS `gangstar3.app`.

> [!NOTE]
> The release exe holds the game's code, translated to C and compiled, and the game's icon. This repository holds no
> game files and no art of the game: a build makes the C code and the icon from your own copy.

## System Requirements

| | Windows |
|---|---|
| Processor | x86 (Intel or AMD). The program is 32-bit |
| System | Windows 10 or 11. Tested on Windows 11 |
| Libraries | Included (`SDL3.dll`) |
| Graphics | OpenGL 2.1 with framebuffer objects. Tested on an NVIDIA RTX 3050 Ti and on integrated AMD Radeon graphics |
| Disk | About 1.8 GB for the game, 23 MB for the port |

**Not supported:** ARM processors, Linux and macOS.

## Setup Instructions (For Players)

1. Get your own copy of the iOS game, `gangstar3.app`, version 1.4.11. An `.ipa` is a zip archive; the folder is
   `Payload\gangstar3.app` inside it.

   > [!IMPORTANT]
   > The port is made from **one build** of the game, and other builds are not supported. The port does not check this
   > itself. `gangstar3.app\gangstar3` **must** be 7,069,968 bytes, with SHA-1
   > `e7728c2bc65bcc857c508f718525dc7e05060dfd`.
   >
   > To check yours: `certutil -hashfile "gangstar3.app\gangstar3" SHA1`

2. Go to [**Releases**](https://github.com/Adriansyah101/GangstarRioCityOfSaints-PC-Port/releases/latest) and
   download `GangstarRioCityOfSaints-PC-Port-V1.0.0-Windows-x86.zip`.

   To check that the download is intact, compare it with `SHA256SUMS.txt` on the same page:
   `certutil -hashfile GangstarRioCityOfSaints-PC-Port-V1.0.0-Windows-x86.zip SHA256`
3. Extract it to a folder you can write to.
4. Copy the contents of your `gangstar3.app` into the empty `gangstar3.app` folder of the extracted folder, so that
   `gangstar3.app\gangstar3` is there.
5. Optional: put your songs in the empty `music` folder (see [Your music](#your-music)).
6. Double-click `gangstar3.exe`. Keep `SDL3.dll` next to it.

The first start writes `gangstar3.ini` with the defaults and a comment for each setting.

### Folders

Everything is written next to `gangstar3.exe`:

| Path | Contents |
|---|---|
| `gangstar3.exe`, `SDL3.dll` | The port |
| `gangstar3.app\` | Your copy of the game (empty in the zip); only read |
| `gangstar3.ini` | Settings |
| `gangstarrio.log` | Log of the last run |
| `gangstarrio.dmp` | Crash dump, written only when the game crashes or stops with an error |
| `savegame\` | Saves, the game's preferences and `controls.ini` (your key and button bindings). Copy this folder to back up your progress |
| `music\` | Your songs and playlists (see [Your music](#your-music)); empty in the zip |
| `screenshots\` | F12 screenshots (created by the first one) |
| `cache\` | Physics and lighting caches, compiled shaders and the PC menu pages (`cache\menus`). Safe to delete; rebuilt on the next start (slower) |
| `cache\update\` | The release check, downloads and the files an update replaced (see [Updates](#updates)) |

### Updating, backing up and uninstalling

- **Your progress** is in the `savegame` folder, with your key bindings. To back up, copy that folder and
  `gangstar3.ini`.
- **To update,** choose **UPDATE NOW** when the main menu shows a new version's patch notes (see [Updates](#updates)).
  To update by hand instead, extract the new version to a new folder, put the game in it as before, and copy the old
  `savegame` folder, `gangstar3.ini` and your songs into it.
- **To uninstall,** delete the folder. The port keeps everything in its own folder.
- **`cache` is safe to delete** at any time. It is made again at the next start.

### Command line

| Option | What it does |
|---|---|
| `--app "<path to gangstar3.app>"` | Use a copy of the game kept somewhere else. Without it, the port looks next to itself, then one and two folders up |

## Controls

Keyboard and mouse, and any XInput or PlayStation (DualShock 4, DualSense) pad. A pad can be plugged in during
play; with several pads, the last one used drives.

The tables list the defaults. Every key and button can be changed in OPTIONS > CONTROLS, in the main menu or the
pause menu:

- The two boxes at the top pick KEYBOARD, MOUSE or GAMEPAD.
- The six tabs are `ON FOOT`, `CAR, BOAT`, `BIKE`, `AIRCRAFT`, `JETPACK` and `RADIO, MENUS`. The selected device and
  tab are shown bright with white text.
- ON FOOT has two pages: `<` and `>` under the list, or the mouse wheel, turn them.
- Click a box, then press the key, mouse button, wheel direction, pad button or trigger to use. Esc cancels. The new
  binding replaces both keys of that action and is removed from any other action in the same tab.
- RESET DEFAULTS restores the shown tab for the shown device.
- Sticks and mouse look are fixed and shown dimmed; clicking one shows FIXED AXIS (the menu click row FIXED
  BUTTON) in the status line for a moment.
- Changes are saved at once to `savegame\controls.ini`; the status line shows SAVED or RESET COMPLETE.
- Control Sensitivity sets the speed of mouse look and the right stick; the middle setting is the default speed.

### On foot

| Action | Keyboard / mouse | Pad |
|---|---|---|
| Move | W A S D, arrows | Left stick |
| Walk | Alt | Left stick part-way |
| Sprint; vault, climb (tap) | Shift | A |
| Look | Mouse | Right stick |
| Shoot, punch | Left button, Space | RT |
| Lock on | Right button | LT |
| Reload | R | X |
| Next / previous weapon | Wheel | D-pad right / left, LB |
| Next / previous item | X / Z | D-pad down / up |
| Use item | G | B |
| Throw a Molotov or football | Hold T, release to throw | Hold LB while the throw icon shows |
| Cover | Ctrl | RB |
| Shops, buildings, other prompts | E | RB when no cover icon shows |
| Enter a vehicle, take the jetpack | F, Enter | Y |
| Get up when knocked down | Space (each press helps) | X |

### Vehicles

| Action | Keyboard / mouse | Pad |
|---|---|---|
| Gas / brake, reverse | W, Up / S, Down (motorbike: W / S) | RT / LT |
| Steer | A, Left / D, Right | Left stick |
| Motorbike: wheelie / stoppie (lean back / forward) | Down / Up | Left stick back / forward |
| Nitro | Shift | A |
| Shoot | Left button, Space | RB |
| Weapons | Wheel | X / B |
| Drive-by target: take, drop | Hold right button; press again to drop | LB |
| Leave | F, Enter | Y |
| Radio: next / previous station | Q / Z | D-pad right / left |
| Radio: off / on | X | D-pad down |
| Side missions | E | D-pad up |

| Aircraft and jetpack | Keyboard / mouse | Pad |
|---|---|---|
| Helicopter: climb / descend | W / S | RT / LT |
| Helicopter: lean forward / back, sideways | Up / Down, A / D | Left stick |
| Helicopter: turn | Left / Right | LB / RB |
| Helicopter, airplane: shoot | Left button, Space | A |
| Helicopter, airplane: weapons | Wheel | X / B |
| Helicopter, airplane: take / drop the target | Right button | D-pad up |
| Airplane: throttle / brake | W / S | RT / LT |
| Airplane: nose down / up | Up / Down | Left stick forward / back |
| Airplane: roll; yaw | A / D; Left / Right | Left stick sideways; LB / RB |
| Jetpack: move | W A S D | Left stick |
| Jetpack: climb (hold) | Up, Shift | RT, A |
| Jetpack: shoot | Left button, Space | RB |

### Sniper scope, tank, turret

| Action | Keyboard / mouse | Pad |
|---|---|---|
| Raise the scope | Shoot with a scoped rifle | RT |
| Aim; shoot | Mouse; left button, Space | Right stick; RT |
| Zoom in / out | Wheel up / down, = / - | RB / LB |
| Leave the scope | Right button | B |
| Tank cannon, turret seat | Left button, Space | RB |

### Menus and display

| Action | Keyboard / mouse | Pad |
|---|---|---|
| Pause, back | Esc | Start; B in menus |
| Continue from the title or INJURED screen | Click, Enter, Space | A |
| Map | M, Tab | Back |
| Close a tip box | Backspace | Back while a tip shows |
| OK on a tutorial that stops the game | Click OK, Enter, Space | A |
| Menu pointer, click | Mouse | Left stick or D-pad, A |
| Quick-save menu (when its icon shows) | F5 | R3 |
| Show the objective again | O | L3 |
| Window / full screen | F11, Alt+Enter | - |
| Screenshot (PNG in `screenshots\`) | F12 | - |
| Quit the game | EXIT on the main menu, then YES | Pointer on EXIT, A, then YES |

Tip boxes shown during play (such as "Get Up Quickly") are drawn at 62% of the iPad size near the top of the
screen and close after 5 seconds of play; time in the pause menu does not count. With `TUTORIAL_AUTO_CLOSE=0` they
keep the iPad size and stay until closed. Tutorials that stop the game keep their size and wait for OK; the mouse
pointer shows while they are open.

On a motorbike, leaning stands in for the iPad's tilt: lean back while on the gas for a wheelie, lean forward
while braking at speed for a stoppie. The keys ramp the lean in; the stick sets it by how far it is pushed. The
tricks are always on (the iPad's Wheelie / Stoppie check box is not on the CONTROLS page). In cars and boats Up and
Down stay gas and brake. In the BIKE tab both lean keys are one row: click it, press the lean-back key, then the
lean-forward key.

With the game in English, the title screen, the INJURED screen, the tutorial tips and the HELP pages name PC
controls instead of touches and tilts. The prompts name the device used last: keyboard and mouse at start, the pad
after any pad button, trigger or stick past its dead zone, and keyboard and mouse again after a key, mouse click or
mouse move. A tip box on screen and the title prompt change at once when the device changes. Tips and HELP pages
show the current binding of each action and follow changes made in OPTIONS > CONTROLS.

The mouse pointer is an arrowhead drawn for this port (`tools/make_cursor.py`): an amber core in an olive-charcoal rim
with a thin silver ring, a dark outline and a drop shadow. It is sized to the window (1/13.8 of its height in pixels,
24 to 160) and the display scale, with its click point at the tip. It shows in the menus, the pause menu and tutorial
boxes that stop the game, and is hidden while the mouse turns the camera.

## Settings

Everything lives in `gangstar3.ini`, created with the defaults and a comment for each key; delete it to restore them.
**OPTIONS > GAME** changes most of the keys from the game.

### In the game

OPTIONS > GAME has four tabs:

- GAME: time of day, random time on CONTINUE, Show Tutorials, Auto GPS and, in the main menu, RESET GAME. There
  is no Orientation setting (an iPad rotation choice). RESET GAME deletes the story progress (`Gangstar3.sav`,
  `Missions.sav`) after its question, so the main menu offers NEW GAME again; options, trophies and `controls.ini`
  stay.
- VIDEO: display mode, resolution, aspect ratio, anti-aliasing, anisotropic filtering, VSync and FPS cap.
- VISUALS, on two pages (`<` and `>` beside the page number): FXAA, alpha to coverage, ambient occlusion, bloom,
  effects quality, reflection quality and water reflections; then vehicle reflections, dynamic shadows, shadow
  quality and the sun and moon.
- GAME PATCH: enhanced far plane, hide touch HUD, auto-close tutorial tips, music shuffle, shader cache,
  background throttle and the Gameloft LIVE button (hidden by default; the service is offline, so the shown
  button opens nothing).

Click a box to step through its values. Each change is written to `gangstar3.ini` at once.
Settings marked `*` apply at the next start; display mode and resolution change the window at once and the drawing
resolution at the next start; music shuffle applies at the next playlist; the others apply at once. RESET DEFAULTS
restores the shown tab. In borderless mode the resolution box shows the desktop size and cannot be changed.

### Keys in `gangstar3.ini`

| Key | Default | Values |
|---|---|---|
| `DISPLAY_MODE` | 0 | 0 window, 1 borderless full screen at the desktop's resolution, 2 exclusive full screen at `FULLSCREEN_WIDTH` x `FULLSCREEN_HEIGHT` |
| `WINDOW_WIDTH`, `WINDOW_HEIGHT` | 0 | Window size in pixels; 0 = three quarters of the desktop's height at its aspect |
| `FULLSCREEN_WIDTH`, `FULLSCREEN_HEIGHT` | 0 | Mode for `DISPLAY_MODE=2`; 0 = the desktop's |
| `ASPECT_4_3` | 0 | 1: the iPad's 4:3 picture with bars at the sides |
| `FPS_CAP` | 60 | Frames per second at most: 0 = no limit, or any whole number. OPTIONS > GAME > VIDEO steps through 30, 40, 45, 50, 60, 72, 75, 82, 90, 100, 120, 144, 165, 180, 240, UNLIMITED, plus the display's refresh rate and the value read from the file when they are not in that list |
| `VSYNC` | 1 | 1 waits for the display's refresh, 0 does not. With 1 and a cap within 2% of the refresh rate (or 0), the game runs at the refresh rate. With any other cap the game waits for each refresh and holds the cap, so `FPS_CAP=75` gives 75 fps on a 165 Hz variable refresh rate panel. With 0, the cap alone paces frames |
| `MSAA_SAMPLES` | 4 | Multisampling of the 3D scene: 0 (off), 2, 4, 8; capped at what the GPU supports |
| `ANISOTROPIC_FILTERING` | 16 | Anisotropic filtering of mipmapped textures: 0 (off), 2, 4, 8, 16; capped at what the GPU supports |
| `BACKGROUND_THROTTLE` | 1 | 1: `BACKGROUND_FPS` (30) frames per second at most while another window has the focus, `MINIMIZED_FPS` (10) while minimized |
| `SHADER_CACHE` | 1 | 1: keep linked shader programs in `cache\shaders`, so later starts skip the shader compiler. 0: compile at every start |
| `POST_AA` | 1 | 1: FXAA smooths the edges of the 3D picture before the HUD is drawn. 0: off |
| `ALPHA_TO_COVERAGE` | 1 | 1: alpha-tested textures (the edges of people and of some car parts) get soft edges from the multisamples while `MSAA_SAMPLES` is 2 or more. 0: off |
| `AMBIENT_OCCLUSION` | 1 | 1: soft contact shadows at corners, curbs and under cars, up to 300 m. 0: off |
| `BLOOM` | 1 | 1: the game's bloom with a blurred glow, a threshold that follows the scene's brightness and a roll-off that keeps bright colours from turning white. 0: as on the iPad |
| `GPU_PROFILE` | 2 | 0 picks by the GPU (LOW on an integrated GPU, HIGH otherwise), 1 LOW (ambient occlusion at half resolution), 2 HIGH |
| `TIME_OF_DAY` | 0 | 0: the game's clock. 1 dawn (07:30), 2 day (12:15), 3 dusk (17:00), 4 night (00:15): the clock moves there when play resumes after the change and at CONTINUE, then runs on (a game day lasts 72 minutes) |
| `RANDOM_TIME_OF_DAY` | 1 | 1: CONTINUE starts at a random time of day, before `TIME_OF_DAY`. 0: at the saved time |
| `REFLECTION_QUALITY` | 2 | 0 off (as on the iPad), 1 LOW: car paint reflects the screen around it, 2 HIGH: the sea also mirrors the city and sky with ripple distortion, and car reflections are finer, 3 picks by the GPU (LOW on an integrated GPU, HIGH otherwise) |
| `WATER_REFLECTIONS` | 1 | 1: the sea mirrors the scene while `REFLECTION_QUALITY` is HIGH. 0: off |
| `VEHICLE_REFLECTIONS` | 1 | 1: car paint reflects the screen around it, faded at the screen edges and on faces turned to the camera, while `REFLECTION_QUALITY` is LOW or HIGH. 0: off |
| `DYNAMIC_SHADOWS` | 1 | 1: cars and people cast shadows from the sun or moon direction, replacing the round blob under them up to the shadow's reach. 0: the blobs |
| `SHADOW_QUALITY` | 2 | 0 picks by the GPU, 1 LOW (1024 map, 25 m reach, 8 taps), 2 HIGH (2048 map, 35 m reach, 16 taps, a wider fade at the edge) |
| `SUN_MOON` | 1 | 1: the sun and moon drawn as discs with a glow, hidden behind buildings and anything nearer. 0: the iPad's sprites |
| `HIDE_TOUCH_HUD` | 1 | 1: hide the touch controls that the keyboard, mouse and pad replace (stick, attack, pedals, steering, cover, get up, throw); minimap, radio, weapon and item icons stay. 0: as on the iPad |
| `TUTORIAL_AUTO_CLOSE` | 1 | 1: tip boxes during play at 62% size, closed after 5 seconds. 0: iPad size, stay until closed |
| `HIDE_GLIVE` | 1 | 1: hide the Gameloft LIVE! button on the main menu. 0: show it (it opens nothing, the service is offline) |
| `MUSIC_SHUFFLE` | 1 | 1: shuffle each playlist from the `music` folder. 0: play it in file name order |
| `ENHANCED_FAR_PLANE` | 1 | 1: the detailed scene and the distant low-detail layer reach twice as far, street props, trees, fences and building details stay drawn to 300-400 m instead of 50-200 m, and people and traffic appear and stay 1.41 times as far with twice as many at once (same density). Uses more memory and CPU. Read at start. 0: as on the iPad |

The game draws at the resolution of the mode it starts in; a window size or display mode changed in VIDEO resizes
the window at once, and the drawing resolution follows at the next start. F11 (or the key set in CONTROLS) and
Alt+Enter switch between window and full screen without a restart.

F12 (or the key or button set in CONTROLS) saves the picture as a PNG in `screenshots\`, named by date and time
(`Gangstar_2026-12-18_08-10-53-477.png`), without leaving the game. Win+Shift+S and other capture tools also get the
current picture, in a window and in borderless or exclusive full screen.

## Your music

Put songs (`.mp3`, `.ogg`, `.wav`, `.flac`) in the `music` folder next to `gangstar3.exe`; the game makes the folder
when it is missing. Each subfolder is a playlist named after the folder; songs right in `music` form "Custom
Playlist". In OPTIONS > SOUND, Playlist cycles None, All Music and every playlist; the choice is saved.

With a playlist chosen, the car radio plays it instead of the stations, as the iPad played its music library: next
station skips to the next song, radio off pauses it, and it pauses with the game and when you get out. The list
repeats, shuffled unless `MUSIC_SHUFFLE=0`. The Music slider sets its volume. Songs are decoded by Windows Media
Foundation; a format Windows cannot decode is skipped and named in `gangstarrio.log`. Playlists are read at start.

## Updates

At each start the port asks GitHub, in the background, for its latest release. When a newer one is out, a window
over the main menu shows its version, date and patch notes, with UPDATE NOW and LATER. The notes scroll with the
wheel, the scroll bar, Up/Down/Page Up/Page Down or the D-pad; Left/Right or Tab pick a button, Enter or A presses
it, Esc or B is LATER. LATER closes the window until the next start. Without a connection, or when GitHub does not
answer, the main menu opens as usual.

UPDATE NOW downloads the release's Windows zip and `SHA256SUMS.txt` into `cache\update`, checks the zip's SHA-256,
then replaces `gangstar3.exe`, `SDL3.dll` and `README.md` and starts the game again. Game files, `savegame\` and
`gangstar3.ini` are not touched. The replaced files are kept in `cache\update\old` until the next start; if one
cannot be replaced, the old files are put back.

## Performance Tips

The frame rate is capped at 60 fps by default. On a slower PC, in this order:

1. Set `ENHANCED_FAR_PLANE` to 0. It is the largest cost, on the processor and the graphics card.
2. On integrated graphics, set effects quality, reflection quality and shadow quality to LOW or AUTO in
   OPTIONS > GAME > VISUALS.
3. Set `MSAA_SAMPLES` to 2 or 0. `POST_AA` still smooths the edges.
4. Turn off `AMBIENT_OCCLUSION` and `DYNAMIC_SHADOWS`.

On a laptop with two GPUs, the exe asks the NVIDIA and AMD drivers for the faster GPU (`NvOptimusEnablement`,
`AmdPowerXpressRequestHighPerformance`); the log's `[gl]` line names the GPU in use.

Shader files are named after the graphics driver. After a driver update, or on a laptop that changes GPU, the old
files are removed and the shaders compiled again on that start.

## Troubleshooting

| Problem | What to do |
|---|---|
| A message says the game has to stop | It gives the reason, which is also in the `[fatal]` or `[fault]` line of `gangstarrio.log` |
| `no gangstar3.app with the game executable next to gangstar3.exe` in the log | The `gangstar3.app` folder is empty or in another place. Copy your game's files into it, so that `gangstar3.app\gangstar3` is there, or give its place with `--app` |
| `loading the game: ...` in the log, or a crash at the start | Your copy may be a different build of the game. Check its size and SHA-1 (step 1 above) |
| "SDL3.dll was not found" | Keep `SDL3.dll` in the same folder as `gangstar3.exe` |
| "Windows protected your PC" (SmartScreen) or an antivirus warning | The exe is not digitally signed. Click **More info**, then **Run anyway**. The source is all here, so you can build the exe yourself, and `SHA256SUMS.txt` lets you check the download |
| The update window says a file could not be replaced | The old files are back and the game goes on. The same release is offered at the next start, or install it by hand |
| A song is skipped | Windows cannot decode it. `gangstarrio.log` names it; convert it to MP3, WAV or FLAC |
| A low frame rate | See [Performance Tips](#performance-tips) |
| A black screen or a crash | Report it (see below) with `gangstarrio.log` and, after a crash, `gangstarrio.dmp` |

## Known Issues

1. **The drawing resolution needs a restart.** A new window size or display mode resizes the window at once, and the
   game draws at that resolution from the next start.
2. **PC prompts are in English only.** In the other languages the title screen, the tips and the HELP pages keep
   the game's own text, which speaks of touches and tilts.
3. **Uneven frames with a cap below a fixed refresh rate.** On a display without variable refresh, a cap that does not
   divide the rate shows some frames longer than others: at 165 Hz, `FPS_CAP=75` gives a mix of 2 and 3 refreshes. Use
   a cap that divides the rate, or `FPS_CAP=0`.
4. **Offline only.** Gameloft's services are long gone, so the game's online buttons open nothing.

### Reporting a bug

Open an issue on the [**Issues**](https://github.com/Adriansyah101/GangstarRioCityOfSaints-PC-Port/issues) page with:

- your Windows version, and your graphics card and driver;
- the port's version, and whether you use a release or a build of your own;
- what happened, and the steps that lead to it;
- `gangstarrio.log`, attached as a file, and `gangstarrio.dmp` after a crash. Each start writes the log anew, so copy it
  before you start the game again. Read what [Privacy](#privacy) says about both first.

## Privacy

The port's only connection is the release check. At each start it asks `api.github.com` for this repository's latest
release. When you choose **UPDATE NOW**, it downloads that release's zip and `SHA256SUMS.txt` from GitHub. GitHub sees
what any download shows: your IP address and the program name `GangstarRioCityOfSaints-PC-Port-updater`. No telemetry,
settings, log, save or other personal data are sent.

The game's own network calls are answered as offline, and nothing goes to Gameloft.

`gangstarrio.log` and `gangstarrio.dmp` stay on your computer until you choose to send them. The log records your
graphics card and driver, display modes, controller names, and the names of your playlists and of the songs played.
Before a line is written, the game's folders and your user folder become `%EXE%`, `%APP%`, `%HOME%` and
`%USERPROFILE%`, your Windows user name and PC name become `%USER%` and `%PC%`, and public IPv4 addresses become `%IP%`.
A name of one or two letters, or one joined to other letters or digits, is not replaced.

The dump holds the stacks and registers of the game's threads and the names of the loaded modules, without their
folders. The same folders, names and addresses, and the values of your environment variables, are blanked in it.

## Build Instructions (For Developers)

You need, on `PATH`:

- Python 3.12 with [Capstone](https://www.capstone-engine.org/) (`pip install capstone`), and
  [Unicorn](https://www.unicorn-engine.org/) (`pip install unicorn`) for the translator tests;
- [llvm-mingw](https://github.com/mstorsjo/llvm-mingw) (clang, i686 target, UCRT);
- [MSYS2](https://www.msys2.org/) with the `mingw-w64-i686-binutils` package in MSYS2's default folder (GNU ld links
  the exe).

SDL3 3.4.20: from `SDL3-devel-3.4.20-mingw.zip` (SDL's GitHub releases), copy the `bin`, `include` and `lib` folders
of its `i686-w64-mingw32` folder into `host/third_party/SDL3`.

Steps, from the repository root, with `gangstar3.app` in the root:

```
python -I tools/recon.py
python -I recomp/discover.py build/obj_cache/gangstar3.armv7 analysis/stage1
python -I recomp/codegen.py build/obj_cache/gangstar3.armv7 analysis/stage1/functions.json build/obj_cache/gen
python -I host/build.py
```

`tools/recon.py` copies the ARMv7 slice out of the bundle; `discover.py` finds the functions; `codegen.py` writes
the C; `host/build.py` compiles it with the host and links `build\gangstar3.exe`. Later builds need only the last
step, which rebuilds only the files whose source or compiler flags changed. A clean build takes about 30 s on 16
threads.

Translator tests (Unicorn):

```
python -I recomp/difftest.py build/obj_cache/gangstar3.armv7 analysis/stage1/functions.json build/obj_cache/test/difftest --states 6
python -I recomp/functest.py build/obj_cache/gangstar3.armv7 analysis/stage1/functions.json build/obj_cache/test/functest --max 100000 --states 3
```

Run options: `--app <folder>`, `--exit-after <seconds>`, `--trace`, `--update-preview <notes.md>` (shows the update
window for the next patch version with these notes; no request is sent, UPDATE NOW only plays the steps). The
`RT_LOG` environment variable moves the log, and the dump with it.

| Variable | Effect |
|---|---|
| `GR_LOG=0` | No log file and no console output; a crash still writes the dump |
| `GR_CRASH_DUMP=0` | No dump |
| `GR_CRASH_TEST=<frame>` | Crashes on purpose at that frame |
| `GR_QUIT_AT=<frame>` | Closes the game at that frame; a crash shows no message box, as with `--exit-after` |

The exit code is 4 after a crash and 3 after a fatal error. The link writes `build/obj_cache/gangstarrio.map`; the exe has
a fixed base, so a host address in the log or the dump is an address in the map of the same build.

### Repository layout

| Where | What |
|---|---|
| [`recomp/`](recomp) | Mach-O reader, function discovery, the ARM / Thumb / VFP / NEON to C translator, import bridges, translator tests (with `tests/tmem.c`) |
| [`runtime/`](runtime) | CPU state, memory macros and helpers used by the generated C |
| [`host/core/`](host/core) | The loader, threads, guest calls, log, crash dump and settings reader |
| [`host/shims/`](host/shims) | The iOS libraries; `gl/` holds OpenGL ES, the window and the effects |
| [`host/games/gangstar/`](host/games/gangstar) | This game's input, menus, options, tips, updater and pointer |
| [`tools/`](tools) | Recon and audit scripts, icon and pointer makers, release packaging |

`.gitignore` keeps out the game, anything taken from it (the icon, the generated C, analysis dumps), SDL3 and the build
output.

### Icon, pointer and release zip

`tools/make_cursor.py` draws the pointer into `host/games/gangstar/cursor.rgba`. It needs Pillow.

`host/build.py` puts the exe icon from `host/games/gangstar/gangstar3.ico` into the exe. When that file is missing it
runs `tools/make_icon.py` (Pillow), which makes it from the `iTunesArtwork` file of the game's .ipa placed in the
repository root; with neither file the exe is built without an icon.

`python -I tools/package.py <folder>` writes the release zip and `SHA256SUMS.txt` to that folder and checks the zip
the way the updater reads it. It refuses an exe without an icon.

## Contributing

Report problems on the [Issues](https://github.com/Adriansyah101/GangstarRioCityOfSaints-PC-Port/issues) page with the
log. For code, a change must build with 0 warnings, and a change in `recomp/` or `runtime/` must pass the translator
tests above.

## Credits

- **[Adriansyah101](https://github.com/Adriansyah101)**, for the port.
- **Gameloft**, for the game.
- **[SDL](https://www.libsdl.org/)**, for the window, input, sound and gamepads.
- **[llvm-mingw](https://github.com/mstorsjo/llvm-mingw)**, for the clang that compiles the port.
- **[MSYS2](https://www.msys2.org/)** and **[mingw-w64](https://www.mingw-w64.org/)**, for the linker.
- **[Capstone](https://www.capstone-engine.org/)**, for function discovery, and
  **[Unicorn](https://www.unicorn-engine.org/)**, for the translator tests.

## License

This software may be modified and distributed under the terms of the MIT license. See the [`LICENSE`](LICENSE) file
for details.

The license covers this project's own code and documents. It does not cover the game, its translated code or its icon,
which stay under their owners' terms. SDL3 is under the zlib license, and `host/core/gangstar.ld` carries the Free
Software Foundation's own notice at the top of the file.
