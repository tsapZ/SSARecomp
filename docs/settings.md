# Settings in Spyro's Adventure

Every setting of the game, page by page, with what it starts with. You find them in two places, and it's the same list:

- **In the game:** F4, or Back + RB on a controller.
- **In Core of Light:** Y (or Tab) on the game's card, before you start it.

You don't have to change anything: the game starts with the *Quality* preset and finds your portal and controller by
itself. "Next start" means the change shows after you start the game again.

## Which settings for my PC?

| Your PC | Set this |
|---|---|
| **Weak or old** (laptop without its own graphics card, handheld) | *Preset* **Performance**. Still not smooth? *Frame rate limit* **30**, that's what the console did. |
| **Normal gaming PC** | *Preset* **Quality**, that's how it starts (on a weak graphics card the setup picks *Performance*). |
| **Strong, with a 4K screen** | *Preset* **Best**. It draws nine times the pixels of the console, so it needs a strong graphics card. |

Turn on *Frame rate display* to see what your PC manages, then go one step up or down.

If the picture looks broken, try *Graphics interface* first, and please [tell me](https://github.com/tsapZ/SSARecomp/issues)
which card you have.

## Graphics

| Setting | Choices (**bold** = how it starts) | What it does |
|---|---|---|
| **Preset**<br><sub>Next start</sub> | Performance / **Quality** / Best / As on the console | Sets the internal resolution and sharpening together.<br>Performance: the game's own 720p picture, upscaled with FSR. For weaker PCs.<br>Quality (recommended): twice the resolution, sharpened. Sharp on a 1440p screen; on a 4K screen FSR enlarges it, much faster than Best.<br>Best: three times the resolution, for 4K screens. Needs a strong graphics card.<br>Each step up roughly halves the frame rate.<br>As on the console: the Xbox 360's 720p picture without sharpening, at 30 FPS. |
| **Internal resolution**<br><sub>Next start</sub> | 1x (720p) / **2x (1440p)** / 3x (4K) / 4x | How finely the game draws its 3D scenes, as a multiple of its own 1280x720.<br>2x: right for a 1440p screen.<br>3x: right for a 4K screen.<br>Higher is sharper but costs a lot: each step roughly halves the frame rate. |
| **Native 3D picture**<br><sub>Next start</sub> | Off (1120x704) / **Native (720p)** | Draws the 3D scene at the screen's size instead of a smaller one.<br>Off: as on the Xbox 360, the scene at 1120x704 stretched to 720p, a bit soft.<br>Native: the scene at 1264x704, just under the 1280x720 screen. Sharper at every internal resolution.<br>At 2x it costs about 12 % of the frame rate, at 1x almost nothing. The Performance preset turns it off. Needs D3D12. |
| **Sharpening**<br><sub>Next start</sub> | Soft / Sharpened (CAS) / **Automatic (FSR 1 when enlarging)** | How the finished picture is scaled to your window.<br>Soft: plain scaling, no sharpening.<br>Sharpened (CAS): best when the internal resolution fits your screen.<br>Automatic: sharpened like CAS when the picture fits the window, enlarged with FSR 1 when the window is bigger (1x, or a 4K screen at 2x).<br>Costs almost nothing. |
| **Sharpening strength**<br><sub>Next start</sub> | **Normal** / More / Maximum | How strongly Sharpened (CAS) sharpens.<br>Normal: gentle.<br>More: brings out texture detail and edges.<br>Maximum: can look grainy. |
| **Smooth gradients (dithering)**<br><sub>Next start</sub> | **On** / Off | Hides colour bands in skies and fog.<br>On: noise too fine to see smooths them out.<br>Off: skies and fog can fall into visible bands.<br>The game draws in 10 bits per colour, the window shows 8. |
| **Texture filtering** | Off / 4x / 8x / **16x** | Keeps floors and walls sharp when you look at them at a shallow angle.<br>Off: they blur in the distance.<br>16x (recommended): sharp into the distance.<br>Costs about 1 % of the frame rate. |
| **HD textures**<br><sub>Next start</sub> | **On** / Off | With an HD texture pack installed (Documents\\Skylanders\\Textures\\&lt;game&gt;): on, the game uses its sharper textures; off, the game's own, as on the console. Without a pack nothing changes. Takes effect when the game starts again. |
| **Extra edge smoothing**<br><sub>Next start</sub> | **Off** / FXAA / FXAA strong | A second edge smoothing over the whole picture, on top of the game's own.<br>Off (recommended).<br>FXAA, FXAA strong: smoother edges, but for now also a darker, paler picture (a known bug). |
| **Glow (bloom)** | **Off (as in the game)** / Weak / Medium / Strong | A soft glow around bright areas and lights.<br>Off: the original look (Spyro's Adventure has the effect but leaves it off).<br>Weak to Strong: the game's own glow switched on, a look it was never tuned for.<br>Costs nothing. |
| **Fullscreen**<br><sub>Next start</sub> | **On** / Off | Starts the game in fullscreen or in a window. |
| **Monitor**<br><sub>Next start</sub> | Automatic, or one of your monitors | Which screen the game opens on, from the next start.<br>Automatic: the one Windows picks, usually the main screen (1). |
| **Window size**<br><sub>Next start</sub> | **Automatic** / 1280x720 / 1920x1080 / 2560x1080 (21:9) / 2560x1440 / 3440x1440 (21:9) / 3840x1600 (24:10) / 3840x2160 / 5120x1440 (32:9) | The window's size outside fullscreen, and the picture size the game works with.<br>Wider than 16:9 (ultrawide): shows more to the sides. |
| **HUD on ultrawide** | **On** / Off | For windows wider than 16:9 (ultrawide).<br>On: in the levels the HUD, the dialogue box and the pause menu sit in the middle 16:9 of the window, in their own proportions (the title and the loading screens stay stretched).<br>Off: stretched to the window's width. |
| **Render path**<br><sub>Next start</sub> | **Automatic** / Fast (RTV) / Exact (ROV) | How the Xbox 360's graphics memory is emulated.<br>Automatic: Fast, but Exact on Intel graphics older than Arc (UHD, Iris), where Fast draws wrong textures.<br>Fast (RTV): the most frames.<br>Exact (ROV): bit for bit, about a third fewer frames. |
| **Graphics card**<br><sub>Next start</sub> | Automatic, or one of your graphics cards | Which graphics card draws the game, for PCs with more than one. |
| **Graphics interface**<br><sub>Next start</sub> | **Automatic (D3D12)** / D3D12 / Vulkan / Native Vulkan (experimental) | How the game talks to the graphics card.<br>D3D12: the tested one, and the only one with the render path above.<br>Vulkan: just as fast, to try if D3D12 causes trouble (crashes, graphics errors).<br>Native Vulkan (experimental): a different renderer, faster on weak graphics cards and handhelds. Not every effect may be right yet, and it has no PlayStation button pictures. |

## Frame rate

| Setting | Choices (**bold** = how it starts) | What it does |
|---|---|---|
| **Frame rate limit** | 30 (as on the console) / **60** / 120 / 144 / 165 / 200 / 240 | The game was made for 30 FPS and keeps its normal speed at higher rates.<br>Best: your screen's refresh rate. If your PC can't reach it, the game simply runs as fast as it can.<br>A few effects (the shine over "Press Start", the portal screen's light) run faster above 30. |
| **VSync** | **On** / Off | Waits for the screen before showing a frame.<br>On: the picture never tears in two when the camera moves.<br>Off: reacts a tiny bit faster but may tear; with a FreeSync or G-Sync screen it follows the game's frame rate instead. |
| **Frame rate display** | On / **Off** | Shows the game's frame rate in the top left corner. F3 switches it in the game too. |
| **Frame rate details** | On / **Off** | Under the frame rate: the lowest, average and highest of the last five seconds. |

## Game

| Setting | Choices (**bold** = how it starts) | What it does |
|---|---|---|
| **Language**<br><sub>Next start</sub> | **Automatic** / English / Deutsch / Français / Español / Italiano | Text and voices.<br>Automatic: the language of Windows, if the game has it. |
| **Skip logo movies**<br><sub>Next start</sub> | On / **Off** | Skips the Activision, XPEC and Toys for Bob logo videos and the legal notice at start-up. |
| **Skip the opening movie** | On / **Off** | Skips the movie at the start of a new game (Eon, about a minute). |
| **Let B skip every talk** | On / **Off** | B skips every talk and cutscene in the levels, also the ones the game doesn't let you skip. From the next level on. |
| **Skip movies with a button** | Off / **Start** / A / Start or A | Ends the movie that is playing when you press this button, as if it had played out. Scenes the game draws itself are not movies and play as usual. |
| **Discord status** | **On** / Off | Shows on your Discord profile which Skylanders game you play, with which Skylander and where, while the Discord app runs on this PC.<br>Your Discord friends see it. Switch it off here if you don't want that. |
| **Volume** | Off ... **100 %** | How loud the game is, heard while you change it.<br>Windows' own volume stays as it is. |
| **Sound output**<br><sub>Next start</sub> | Automatic / **Stereo** | Stereo (the default) mixes the sound down to two channels, so no voices are lost with headphones or two speakers, whatever Windows has the output set up as.<br>Automatic plays surround sound when Windows has the output set up for it: pick it for real surround speakers. Takes effect after a restart. |

## Camera

| Setting | Choices (**bold** = how it starts) | What it does |
|---|---|---|
| **Free camera** | On / **Off** | Two more cameras besides the game's own: a third-person camera behind your Skylander and one you turn yourself. LT + R3 switches between the three; LT + right stick (or the right mouse button) turns the camera. The game takes its camera back in talks and cutscenes. |
| **Field of view** | As in the game / 60° / 70° / 80° / 90° / **100°** / 110° / 120° / 130° | The field of view of the third-person and turned cameras (horizontal). The game's own camera keeps the game's. |
| **Turning speed** | 0.5x / 0.75x / **1x** / 1.25x / 1.5x / 2x | How fast the right stick turns the camera. |
| **Invert left / right** | On / **Off** | Right on the right stick (or the mouse) turns the camera the other way. |
| **Invert up / down** | On / **Off** | Up on the right stick (or the mouse) turns the camera the other way. |
| **Mouse look** | **On** / Off | Holding the right mouse button, the mouse turns the camera. |
| **Third person: distance** | 6 / 8 / **10** / 12 / 15 / 20 | How far the third-person camera stays behind your Skylander. |
| **Third person: angle down** | 0° / 10° / 15° / **20°** / 25° / 30° / 40° | How far the third-person camera looks down at your Skylander, in degrees. |

## Portal

| Setting | Choices (**bold** = how it starts) | What it does |
|---|---|---|
| **Portal used**<br><sub>Next start</sub> | **Automatic (menu + real portal)** / Virtual (menu only) / Real USB portal only / None | Where the figures come from.<br>Automatic: the portal menu (Xbox button) puts figures on, and a real Portal of Power works as soon as it's plugged in, for the figures you have and the ones you don't.<br>Virtual: only the menu; a real portal is ignored.<br>USB only: just the real portal.<br>None: no portal at all.<br>Real figures are backed up in figures\\real before the game writes to them. |
| **Menu opens by itself** | **On** / Off | When the game asks for a Skylander, the portal menu comes up for that player. |
| **Take the Skylander off** | On / **Off** | What opening the portal menu during play does.<br>Off: your Skylander stays on and the game pauses.<br>On: your Skylander comes off, as if you lifted the toy, and the game shows its own portal screen. Closing the menu puts it back on. |
| **Only my figures** | On / **Off** | The portal menu lists only the figures you have a figure file for, in Documents\\Skylanders\\Figures (for example dumps of your own toys).<br>Off: every Skylander of the game. |
| **Later games' figures** | On / **Off** | Also shows the tabs of later games, with figures of the Skylanders this game knows.<br>Those figures are among each Skylander's versions (Y) anyway; the game plays them as its own. |

## Menu buttons

| Setting | Choices (**bold** = how it starts) | What it does |
|---|---|---|
| **Portal menu** | **Xbox, Back+Start, hold Back** / Xbox button only / Back+Start, hold Back / Back+Start only | What opens the portal menu on a controller (keyboard: F6). Applies to every controller.<br>If the Xbox button also opens the Xbox Game Bar, turn the Game Bar off in Windows. |
| **Portal overview** | **Back+Y** / Back+B / Off | Opens the portal overview: see what is on the portal and take each figure or the magic item off on its own (keyboard: F5). |
| **Quick swap** | **Back+X** / Off | Puts the Skylander you played before back on the portal without opening the portal menu; press it again to swap back (keyboard: F2). |
| **Player menu** | **L3+R3 (press both sticks)** / Back+LB / Off | Opens the player menu: which controller plays as which player (keyboard: F9). |
| **Gather players** | **Back+L3** / Off | Brings the other players to the one who presses it, e.g. when player 3 got left behind. Only with a third player. |
| **Settings menu** | **Back+RB** / Back+X | Opens this menu (keyboard: F4). With Back+X, Quick swap has no button. |
| **Keyboard and mouse** | **On** / Off | Play with the keyboard as a controller. |
| **Keyboard plays as** | **Player 1** / Player 2 | Which player the keyboard is. Controllers are assigned in the player menu (L3 + R3). |
| **Button prompts**<br><sub>Next start</sub> | **Automatic** / Xbox / PlayStation / Nintendo | Which buttons the game's prompts show. Automatic: those of the controller that pressed a button last (a PlayStation or Nintendo one; others, and pads through Steam Input, show Xbox). Nintendo's go by position: the bottom button is B. The PlayStation icons are by Laytonator2, the others this project's own. Takes effect when the game starts again; with the Vulkan renderer the game keeps its own. |

## Extras

| Setting | Choices (**bold** = how it starts) | What it does |
|---|---|---|
| **Third player (experimental)**<br><sub>Next start</sub> | On / **Off** | A third Skylander on the portal plays as player 3, with the third controller. Experimental: the parts made for two players (cannons, minigames) aren't all checked yet.<br>Off: a third figure is 'too many', as in the original. |
| **Fourth player (experimental)**<br><sub>Next start</sub> | On / **Off** | A fourth Skylander on the portal plays as player 4, with the fourth controller. Only with Third player on; experimental like it. With four players the game has no room left for a magic item or an adventure pack.<br>Off: a fourth figure is 'too many'. |
| **Show cheats** | **On** / Off | Off takes every cheat off this page and switches them off; achievements unlock as usual again. The page leaves them out from the next time the menu opens. |
| **Cheats pause achievements** | **On** / Off | On, achievements don't unlock while a cheat is on. Off, they unlock with cheats on too; they are only on this PC either way. |
| **No health loss** | On / **Off** | Your Skylanders' health keeps refilling to full.<br>While this is on, achievements don't unlock (unless Cheats pause achievements is off). |
| **Full gold** | On / **Off** | Every Skylander you put on the portal comes with full gold (65000) and keeps it like gold it earned. Its backups (portal menu &gt; details &gt; Y) still have the old amount.<br>While this is on, achievements don't unlock (unless Cheats pause achievements is off). |
| **Always crit** | On / **Off** | Every hit of your Skylanders is a critical hit.<br>While this is on, achievements don't unlock (unless Cheats pause achievements is off). |
| **Elemental power everywhere** | On / **Off** | Your Skylanders get their element's bonus in every area, as if each area were theirs.<br>While this is on, achievements don't unlock (unless Cheats pause achievements is off). |
| **Gold multiplier** | **Off** / x2 / x3 / x5 / x10 | Gold your Skylanders pick up counts this many times. The game saves it to the figure like any gold it earns, up to its limit of 65000.<br>While this is on, achievements don't unlock (unless Cheats pause achievements is off). |
| **XP multiplier** | **Off** / x2 / x3 / x5 / x10 | XP your Skylanders pick up counts this many times, so they level up faster. The game saves the levels to the figure.<br>While this is on, achievements don't unlock (unless Cheats pause achievements is off). |
| **Unused voice lines** | On / **Off** | Gill Grunt's hose starts with the animation, valve sound and voice line his files have for it, which the game never plays. From the next level on. |

## More

- The menu also has a **Keyboard** page (every key of the game, yours to change) and a **Controller** page.
- *Advanced* has the raw list of every setting there is, also on F11. Most of it is for looking into problems.
- Something is unclear or missing here? [Ask](https://github.com/tsapZ/SSARecomp/issues) or come to the
  [Discord](https://discord.gg/H86sdTmWG7).

<sub>This page is made from the game's own menu texts (Core of Light, `maintainer/settings_doc.py`).</sub>
