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

Turn on *Show FPS* to see what your PC manages, then go one step up or down.

If the picture looks broken, try *DirectX or Vulkan* first, and please [tell me](https://github.com/tsapZ/SSARecomp/issues)
which card you have.

## Graphics

| Setting | Choices (**bold** = how it starts) | What it does |
|---|---|---|
| **Preset**<br><sub>Next start</sub> | Fastest / Performance / **Quality** / Best / As on the console | Sets the most important picture settings for you, all at once.<br>Performance: for weaker PCs.<br>Quality (recommended): for most gaming PCs. Sharp on screens up to 1440p, and much faster than Best on a 4K screen.<br>Best: for 4K screens and a strong graphics card.<br>Fastest: for laptops and PCs without a graphics card of their own. A bit softer than on the Xbox 360.<br>As on the console: the picture of the Xbox 360, at 30 FPS.<br>From Performance to Quality to Best, each step roughly halves the frame rate. |
| **Resolution**<br><sub>Next start</sub> | 1x (720p) / **2x (1440p)** / 3x (4K) / 4x | How finely the game draws its picture. 1x is close to the console.<br>2x: sharp on screens up to 1440p.<br>3x: for 4K screens.<br>Higher is sharper but slower: each step roughly halves the frame rate. |
| **Base resolution**<br><sub>Next start</sub> | Low (1024x576) / Original (1120x704) / **Full (720p)** | How large the game draws its 3D world, before "Resolution" makes it larger.<br>Low: softer, for weak PCs.<br>Original: as on the Xbox 360, a bit soft.<br>Full: sharper at every step of "Resolution".<br>Full costs about 12 % of the frame rate at 2x and almost nothing at 1x. Only works with DirectX 12. |
| **Sharpening**<br><sub>Next start</sub> | Off / On / **Automatic** | Makes the finished picture crisper.<br>Off: a softer picture.<br>On: sharper.<br>Automatic (recommended): sharper too, and better than On when your screen is larger than the picture.<br>Costs almost nothing. The methods behind it are called CAS and FSR. |
| **Sharpening strength**<br><sub>Next start</sub> | **Normal** / High / Maximum | How strongly "Sharpening" works.<br>Normal: gentle.<br>High: shows more fine detail.<br>Maximum: can look grainy.<br>Changes nothing while "Sharpening" is off, or while Automatic enlarges the picture (for example 2x on a 4K screen). |
| **Smooth sky and fog**<br><sub>Next start</sub> | **On** / Off | The colours of skies and fog fade softly into each other.<br>Off: you may see stripes in them. |
| **Distance sharpness** | Off / 4x / 8x / **16x** | Keeps floors and walls sharp, also far away from you.<br>Off: they blur in the distance.<br>16x (recommended): sharp all the way.<br>Costs about 1 % of the frame rate. Many games call this texture filtering. |
| **HD textures**<br><sub>Next start</sub> | **On** / Off | Uses the sharper pictures of an HD texture pack that you have put into Documents\\Skylanders\\Textures\\&lt;game&gt;.<br>Off: the game's own, as on the console.<br>Without a pack nothing changes. |
| **Extra smooth edges**<br><sub>Next start</sub> | **Off** / On / Strong | Smooths jagged edges once more, over the whole picture.<br>Off (recommended).<br>On, Strong: smoother edges, but for now the picture also gets darker and paler (a known bug). |
| **Glow** | **Off (original)** / Weak / Medium / Strong | A soft shine around bright places and lights.<br>Off: as on the console. The game has this effect but never uses it.<br>Weak to Strong: the shine is on. The game was never tuned for it.<br>Costs nothing. Many games call this bloom. |
| **Fullscreen**<br><sub>Next start</sub> | **On** / Off | The game fills the whole screen.<br>Off: it runs in a window. |
| **Monitor**<br><sub>Next start</sub> | Automatic, or one of your monitors | Which screen the game opens on, from the next start.<br>Automatic: the one Windows picks, usually the main screen (1). |
| **Window size**<br><sub>Next start</sub> | **Automatic** / 1280x720 / 1920x1080 / 2560x1080 (21:9) / 2560x1440 / 3440x1440 (21:9) / 3840x1600 (24:10) / 3840x2160 / 5120x1440 (32:9) | How large the window is when fullscreen is off.<br>Automatic (recommended): in fullscreen the game takes the shape of your screen.<br>Wider than 16:9 (ultrawide): shows more to the sides, in fullscreen too.<br>A larger window doesn't make the picture finer, "Resolution" does that. |
| **Ultrawide: menus not stretched** | **On** / Off | Only for screens and windows wider than 16:9 (ultrawide).<br>On: in the levels, health bars, the dialogue box and the pause menu keep their normal shape, in the middle of the picture. The title and the loading screens stay stretched.<br>Off: they are stretched to the full width. |
| **Graphics accuracy**<br><sub>Next start</sub> | **Automatic** / Fast / Exact | How exactly your PC copies the graphics of the Xbox 360.<br>Automatic (recommended): picks what suits your graphics card.<br>Fast: the highest frame rate.<br>Exact: worth a try when surfaces look wrong. Costs about a third of the frame rate.<br>Only works with DirectX 12. |
| **Graphics card**<br><sub>Next start</sub> | Automatic, or one of your graphics cards | Which graphics card draws the game, for PCs with more than one. |
| **DirectX or Vulkan**<br><sub>Next start</sub> | **Automatic (DirectX 12)** / DirectX 12 / Vulkan / New Vulkan (experimental) | Two ways for the game to use your graphics card. If all is well, leave it on Automatic.<br>DirectX 12: tested the most.<br>Vulkan: just as fast. Worth a try when the game crashes or the picture looks wrong.<br>New Vulkan (experimental, was called Native Vulkan): faster on weak graphics cards and handhelds. Some effects may look wrong, and there are no PlayStation button icons. |

## Frame rate

| Setting | Choices (**bold** = how it starts) | What it does |
|---|---|---|
| **Frame rate limit** | 30 (original) / **60** / 120 / 144 / 165 / 200 / 240 | How many pictures a second the game shows at most: more looks smoother. The game was made for 30 and keeps its normal speed above that.<br>Best: as many as your screen can show (60, 144 ...). If your PC can't reach that, the game runs as fast as it can.<br>A few effects run faster above 30: the shine over "Press Start" and the light on the portal screen. |
| **VSync** | **On** / Off | Keeps the picture from tearing.<br>On: the picture never splits in two when the camera moves.<br>Off: reacts a tiny bit faster, but the picture can tear. Good with a FreeSync or G-Sync screen. |
| **Show FPS** | On / **Off** | Shows the game's frame rate in the top left corner. F3 switches it in the game too. |
| **Show FPS details** | On / **Off** | Under the frame rate: the lowest, average and highest of the last five seconds. |

## Game

| Setting | Choices (**bold** = how it starts) | What it does |
|---|---|---|
| **Language**<br><sub>Next start</sub> | **Automatic** / English / Deutsch / Français / Español / Italiano | Text and voices.<br>Automatic: the language of Windows, if the game has it. |
| **Skip logos**<br><sub>Next start</sub> | On / **Off** | Skips the Activision, XPEC and Toys for Bob logo videos and the legal notice at start-up. |
| **Skip intro movie** | On / **Off** | Skips the movie at the start of a new game (Eon, about a minute). |
| **Skip dialogue with B** | On / **Off** | B skips all dialogue and cutscenes in the levels, even those the game doesn't let you skip. Takes effect from the next level on. |
| **Skip movies with a button** | Off / **Start** / A / Start or A | Ends the movie that is playing when you press this button, as if it had played out. Scenes the game draws itself are not movies and play as usual. |
| **Discord status** | **On** / Off | Shows on your Discord profile which Skylanders game you play, with which Skylander and where, while the Discord app runs on this PC.<br>Your Discord friends see it. Switch it off here if you don't want that. |
| **Volume** | Off ... **100 %** | How loud the game is, heard while you change it.<br>Windows' own volume stays as it is. |
| **Sound output**<br><sub>Next start</sub> | Automatic / **Stereo** | Stereo (recommended): you hear every voice with headphones or two speakers, whatever Windows is set to.<br>Automatic: surround sound, for real surround speakers that are set up in Windows. |

## Camera

| Setting | Choices (**bold** = how it starts) | What it does |
|---|---|---|
| **Free camera** | On / **Off** | Two more cameras besides the game's own: a third-person camera behind your Skylander and one you turn yourself. LT + R3 switches between the three; LT + right stick (or the right mouse button) turns the camera. During dialogue and cutscenes the game uses its own camera. |
| **Field of view** | As in the game / 60° / 70° / 80° / 90° / **100°** / 110° / 120° / 130° | How much you see at once with the third-person camera and the one you turn yourself. Higher shows more to the sides.<br>The game's own camera stays as it is. |
| **Turning speed** | 0.5x / 0.75x / **1x** / 1.25x / 1.5x / 2x | How fast the right stick turns the camera. |
| **Invert left / right** | On / **Off** | Right on the right stick (or the mouse) turns the camera the other way. |
| **Invert up / down** | On / **Off** | Up on the right stick (or the mouse) turns the camera the other way. |
| **Mouse look** | **On** / Off | Hold the right mouse button and move the mouse to turn the camera. |
| **Third person: distance** | 6 / 8 / **10** / 12 / 15 / 20 | How far the third-person camera stays behind your Skylander. |
| **Third person: camera angle** | 0° / 10° / 15° / **20°** / 25° / 30° / 40° | How far the third-person camera looks down at your Skylander, in degrees. |

## Portal

| Setting | Choices (**bold** = how it starts) | What it does |
|---|---|---|
| **Portal**<br><sub>Next start</sub> | **Automatic (menu + real portal)** / Virtual (menu only) / Real portal only / None | Where the figures come from.<br>Automatic: the portal menu (Xbox button) has every figure, and a real Portal of Power works too as soon as it's plugged in.<br>Virtual: only the menu; a real portal is ignored.<br>Real portal only: no menu.<br>None: no portal at all.<br>Real figures are backed up in figures\\real before the game writes to them. |
| **Open menu automatically** | **On** / Off | When the game asks for a Skylander, the portal menu comes up for that player. |
| **Menu takes Skylander off** | On / **Off** | What happens when you open the portal menu while playing.<br>Off: your Skylander stays on and the game pauses.<br>On: your Skylander comes off, as if you lifted the toy, and the game shows its own portal screen. Closing the menu puts it back on. |
| **Show only my figures** | On / **Off** | The portal menu lists only the figures you have a figure file for, in Documents\\Skylanders\\Figures (for example copies of your own toys).<br>Off: every Skylander of the game. |
| **Figures from later games** | On / **Off** | Also shows the tabs of later games, with figures of the Skylanders this game knows.<br>Those figures are among each Skylander's versions (Y) anyway; the game plays them as its own. |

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
| **Keyboard plays as** | **Player 1** / Player 2 | Which player the keyboard controls. Controllers are assigned in the player menu (L3 + R3). |
| **Button icons**<br><sub>Next start</sub> | **Automatic** / Xbox / PlayStation / Nintendo | Which buttons the game shows in its hints.<br>Automatic: those of the controller you used last. PlayStation and Nintendo controllers get their own icons, all others show Xbox, also controllers through Steam Input.<br>Nintendo: by position, the bottom button is B.<br>With Vulkan the game keeps its own icons. The PlayStation icons are by Laytonator2. |

## Extras

| Setting | Choices (**bold** = how it starts) | What it does |
|---|---|---|
| **Third player (experimental)**<br><sub>Next start</sub> | On / **Off** | A third Skylander on the portal plays as player 3, with the third controller: press A on it once players 1 and 2 are in. Experimental: the parts made for two players (cannons, minigames) aren't all checked yet.<br>Off: a third figure is 'too many', as in the original. |
| **Fourth player (experimental)**<br><sub>Next start</sub> | On / **Off** | A fourth Skylander on the portal plays as player 4, with the fourth controller. Needs "Third player" on, and is just as experimental. With four players the game has no room left for a magic item or an adventure pack.<br>Off: a fourth figure is 'too many'. |
| **Show cheats** | **On** / Off | Off takes every cheat off this page and switches them off; achievements unlock as usual again. |
| **No achievements with cheats** | **On** / Off | On: while a cheat is on, achievements don't unlock.<br>Off: they unlock with cheats too.<br>Your achievements are only on this PC either way. |
| **Invincible** | On / **Off** | Your Skylanders' health keeps refilling to full.<br>While this is on, achievements don't unlock (unless "No achievements with cheats" is off). |
| **Max gold** | On / **Off** | Every Skylander you put on the portal comes with full gold (65000) and keeps it like gold it earned. Its backups (portal menu &gt; details &gt; Y) still have the old amount.<br>While this is on, achievements don't unlock (unless "No achievements with cheats" is off). |
| **Always critical hits** | On / **Off** | Every hit of your Skylanders is a critical hit.<br>While this is on, achievements don't unlock (unless "No achievements with cheats" is off). |
| **Elemental power everywhere** | On / **Off** | Your Skylanders get their element's bonus in every area, as if each area were theirs.<br>While this is on, achievements don't unlock (unless "No achievements with cheats" is off). |
| **Gold multiplier** | **Off** / x2 / x3 / x5 / x10 | Gold your Skylanders pick up counts this many times. The game saves it to the figure like any gold it earns, up to its limit of 65000.<br>While this is on, achievements don't unlock (unless "No achievements with cheats" is off). |
| **XP multiplier** | **Off** / x2 / x3 / x5 / x10 | XP your Skylanders pick up counts this many times, so they level up faster. The game saves the levels to the figure.<br>While this is on, achievements don't unlock (unless "No achievements with cheats" is off). |
| **Unused voice lines** | On / **Off** | Gill Grunt's hose starts with an animation, a valve sound and a voice line that are in the game's files but never used. Takes effect from the next level on. |

## More

- The menu also has a **Keyboard** page (every key of the game, yours to change) and a **Controller** page.
- *Advanced* has the raw list of every setting there is, also on F11. Most of it is for looking into problems.
- Something is unclear or missing here? [Ask](https://github.com/tsapZ/SSARecomp/issues) or come to the
  [Discord](https://discord.gg/H86sdTmWG7).

<sub>This page is made from the game's own menu texts (Core of Light, `maintainer/settings_doc.py`).</sub>
