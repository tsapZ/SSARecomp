# Status

Updated at the end of every session. Only record what a build actually did.

## Current state (2026-10-21)

| Area | State |
|---|---|
| Repository | scaffolded from SwapForceRecomp: build, app, portal (emulated, USB, hybrid), portal / player / settings menus, input scripts and test tools; none of its game hooks or archive readers |
| Game data | disc extracted into `rom/` (1,142 files), `default.xex` hash pinned |
| Codegen | works: 323 files, no analysis errors, no `config/default.toml` entries needed so far |
| Boot | title screen, main menu, save slots, new game, intro movies |
| In-game | Chapter 1 (Shattered Island): the opening cutscenes play through with their voices, then the player has control: walking, camera, attacks, mission messages; 30 FPS like the console |
| Picture | the 3D scene is 1120x704 on the 360, stretched to 720p; F4 > Grafik > "Natives 3D-Bild" draws it at 1264x704 (experimental, off by default; 86.0 instead of 86.7 FPS in Chapter 1) |
| Frame rate | 30 FPS by default as on the console; `frame_rate_limit` (F4 > Bildrate) lets it run as fast as the PC allows (50-91 FPS in Chapter 1 at 1080p, scale 2); cutscenes and walking keep their speed |
| Audio | works; the game mixes stereo only: center and LFE silent, the rear channels below 1 % in the title, intro and Chapter 1 (measured 2026-10-20 with a temporary per-channel peak log of the guest's 6-channel render frames), so a 5.1 device gets the front pair, as from the console |
| Portal | emulated portal: figures are read, shown with their portal card and swapped during play (Spyro for Eruptor); the game writes their progress back to the figure file |
| Portal menu | opens by itself on the game's "place a Skylander" screen for player 1 and 2 (or with Guide), lists this game's figures by element with the game's portraits, item names and hats; the portal check on "zu viele Skylander" and "zu viele Spielzeuge"; German with the game |
| SDK | our fork `tsapZ/rexglue-sdk`, branch `skylanders` (shared with SwapForceRecomp and later games): the rexglue-sdk commit SwapForceRecomp uses plus two fixes, each also on its own branch (`fix/ring-buffer-reinit`, `fix/xma-stream-end`) |

## 2026-10-20: session log

- **Scaffold:** copied from SwapForceRecomp (its tracked files at 96fad5d), renamed, its Swap
  Force-specific parts left out (hooks, the Alchemy archive readers, the magic moment watch, the
  game art), docs started new. Submodules: the same rexglue-sdk commit and the portal fork's
  `feature/portal-menu` branch.
- **Disc:** extracted with `extract-xiso` (1,142 files). Other file formats than Swap Force and
  ten languages: docs/game/spyros-adventure.md.
- **Codegen and build: work at the first try.** `just regen-release` (SDK, codegen, game) took
  6 minutes; codegen reported no analysis errors (unlike Swap Force, which needed one
  `[functions]` entry) and wrote 323 files. Title `415608AB`, version `0.0.0.2`, built
  2011-08-22. Unit tests pass (15).
- **First boot: black screen, the game waited for the GPU forever.** Without a debugger on the
  machine, a new input script command `stacks` (src/dev/write_watch.cpp: suspends each thread,
  unwinds it with the binary's own unwind data and names recompiled frames by guest function)
  showed the main thread ("Game Master") in `RtlEnterCriticalSection` and the job worker spinning
  in `sub_822A05F0`, the D3D fence wait with its 5-second watchdog. The GPU had logged
  "ExecutePacketType0 overflow" twice. Logging the ring buffer showed why: the game calls
  `VdInitializeRingBuffer` three times (it recreates its device), and the SDK reset only the read
  pointer. The old ring's write pointer ran the new buffer's leftovers, and the game's first real
  write pointer, below it, read as a wrap through the whole ring into a `0x0BADF00D` guard the
  game keeps 8 KB before its end: that batch and its fence were dropped. Swap Force sets the ring
  up once, so it never hit this.
- **Fix in the SDK** (fork branch `fix/ring-buffer-reinit`): a new ring starts with the "no write
  pointer yet" sentinel, and the command processor's worker restarts at 0 when it sees a new ring.
  After it: logos, intro, title screen, autosave notice, main menu and the save slot list, with no
  GPU errors in the log. Missing optional files (`update:\tuning.lxb`, `game:\UserOptions.lxb`,
  some per-level audio banks) are only logged, as on the console.
- **Portal works unchanged.** The game resolves `XamInputNonControllerGetRaw/SetRaw` at run time
  (`XexGetProcedureAddress`, ordinals 0x4A1/0x4A2) instead of importing them, and talks to the
  portal the way Swap Force does: reset, activate, status polls, `A 01` + `S` every 10 seconds, and
  `Q` reads of every block of a figure on it (the query's slot byte is `0x10`/`0x20` + slot). With
  a figure on the portal (`--portal_figure`, a copy) it shows the figure's portal card.
- **Second hang: every voiced line stalled its cutscene.** The intro stood on its first subtitle
  with the speaker walking on the spot; START skipped it, and the next line stalled the same way.
  Audio itself worked (output level logged per second: movies, menu music, ambience). Logging the
  reads of `audio\streaming.pck` showed each line's Wwise file being read; its header (XMA2,
  mono, 44.1 kHz) promises e.g. 49,280 samples. Counting the decoder's output per XMA context:
  every stream came out exactly one frame short (384 of 385 subframes, 376 of 377, 1,328 of
  1,329), and those contexts were never released: Wwise waits for the rest. Cause in the SDK: the
  start-padding realignment (rexglue-sdk f24299f) writes each frame's block once the next frame
  is decoded, so the last frame of a stream never came out.
- **Fix in the SDK** (fork branch `fix/xma-stream-end`): when the input has run out, the carried
  tail becomes one final block. After it the opening plays through by itself: chapter card,
  Hugo's and Eon's lines, then gameplay with the HUD.
- **Language: `auto` is the new default**, the Windows display language when it is one of the
  five (else English). German checked in game: menus ("SPIEL WÄHLEN", "Skylands-Abenteuer"),
  subtitles and voices, and the voiced lines play through. The installer offers all five.
- **Portal menu** (portal fork): opens with Guide on the game's "Bitte setze einen Skylander auf
  das Portal of Power" screen, shows the "Spyro's Adventure" figures by element, and placing
  Spyro through it gets the game's portal card and Hugo's line for Spyro by name. The menus took
  German only from `language = "german"`; they now follow the language the game runs in
  (`user_language`), so "auto" works (portal fork 9e7b5c7, also in SwapForceRecomp).
- **Playing:** after skipping the opening, Spyro walks, the camera follows, fire breath and the
  mission message ("Rette die Dorfbewohner") work, 30 guest FPS. Swapping Spyro for Eruptor on
  the emulated portal mid-level brings Eruptor in with his card and HUD.
- **Intro skip** (`skip_intro`, on; `skip_opening_movie`, off; both on the F4 game page): a
  midasm hook in BinkOpen (0x829EC1CC, found from "Not a Bink file.") sets the frame count of
  the legal notice, the Activision, XPEC and Toys for Bob logos and optionally the new-game movie
  (`sl_sc01.bik`, Eon, 62 s) to 1, as in Giants and Swap Force. The title screen comes after
  about 5 s instead of 40; with the opening movie skipped, a new game goes straight to the
  in-engine intro. Saves work: slot 1 lists its progress and three Skylanders.
- **The portal menu opens by itself** at the game's "place a Skylander" prompt
  (src/game/portal_prompt_watch.cpp). Found from the prompt text: its string table entry
  (`0x42F96B38`, hash `0x049B83C4` for player 1, `0x9D92D27E` for player 2), a read watch on it,
  and the code loading those hashes, `sub_827E78F0`, which picks the prompt from one object: a
  function-local static at `0x82C569B0` (mode at +56: 2 = prompt up, 4 = a figure coming in,
  0 = playing; player 1's and player 2's "has a Skylander" bytes at +32/+195 and +36/+194). The
  watch polls it every 30 ms like SwapForceRecomp's magic moment watch. Verified: the menu came up
  with the prompt, A placed Spyro from "Zuletzt", the game showed his card and Hugo's line.
- **Portal check on "Es befinden sich zu viele Skylander auf dem Portal of Power":** that screen
  also has mode 2; +52 tells it apart (0 = asking, 1 = too many Skylanders). Before this the
  watch took it for "player 2, place a Skylander". Now it opens the portal check, which lists
  the figures; marking Eruptor and "Fortfahren" took him off and the game went on with Spyro.
- **"Zu viele Spielzeuge auf dem Portal of Power" is no longer taken for player 2's prompt.**
  With Anvil Rain and Darklight Crypt on the portal the game showed that screen with mode 2 and
  +52 = 0, as for its request, and with player 2's bytes empty, so the watch logged "the game asks
  player 2" and would have opened the menu for player 2. The selector has more cases than its
  fields show (it checks the extra toy at +228 against the portal's slots first), so the watch
  now reads the text the game shows instead: the HUD (static at `0x82C56AF8`, `sub_82204058`)
  keeps its portal message at +3260, and the text element at +376 of it holds the text's hash at
  +432 (`sub_82695070` -> `sub_8267B808`). The selector loads seven such texts: the request for
  player 1 and for player 2, "zu viele Skylander", and four "too many" texts for toys (different
  kinds), magic items, pets and location elements. Measured with each case on screen: the
  request for player 1 opens the menu for player 1, the toys screen opens the portal check for
  items (Spyro, Ambossregen, Düstergruft listed), player 2's request (pad 2 pressed A to join)
  opens it for player 2, and "zu viele Skylander" still opens the check for Skylanders.
- **The game's own pictures in the portal menu** (src/game/ui_images.cpp): `uigameimage.str` is a
  zlib-packed archive of 737 UI pictures ("APKF" packages, each a Xenos texture: fetch constant,
  128x128 tiled DXT5). The menu now shows each Skylander's HUD portrait (`toy_<name>_hud`, the
  game's internal names, e.g. `airdragon` for Whirlwind; all 37 checked by eye) on its card and in
  the details panel, and the game's element symbols (`ico_element_<element>_l`). The archive also
  has the round character icons, the hats (`<hat>_lg`), larger character pictures (`<name>_vs`),
  the Soul Gems' pictures (`upgradeNNN`, used since 2026-10-21, see the upgrades), level pictures
  and the collection frames, not used yet. Magic
  items: Ghost Swords, Healing Elixir, Sky-Iron Shield and Winged Boots have pictures of their own
  (its Battle Mode power-ups), Anvil Rain uses the Anvil Hat's anvil; Hidden Treasure, Time
  Twister, Sparx and the adventure packs keep the menu's symbol.
- **The game's own names for magic items and adventure packs** (src/game/game_text.cpp):
  `text\<lang>\global.lxb` is a table of 2335 texts keyed by the CRC-32 of the game's key
  ("Anvil" = "Ambossregen", "Hourglass" = "Zeitwender", "Level_036" = "Düstergruft"), strings
  UTF-8 or cp1252 mixed. The menu shows them in the game's language. The same table has every
  upgrade's name and description (`GriffinUp09` "Mehr Bumm!") and the hats' names and bonuses
  (`propeller_hat`); the hats' numbers in the figure data are not mapped yet, so neither is used.
- **Frame rate above 30.** The earlier finding "the swap word already has interval 1, and
  `frame_rate_limit=60` still gives 30" held for 60: a frame takes about 19 ms here, so with a
  60 Hz vblank each frame waits for the second one. With a higher limit the vblank comes more
  often and the game runs as fast as it can: 72 FPS on the title screen with 144, 52 at the
  portal prompt, 50-91 in Chapter 1 with 240 (1080p, scale 2). Game speed: the opening cutscenes
  run through in 72.6 s at 30 FPS and 71.5 s uncapped (the second is loading), and 2.5 s of walking
  ends at the same spot. The setting is `frame_rate_limit` on F4 > Bildrate, 0 (30 FPS) by
  default, as in GiantsRecomp.
- **Hats in the details view** (src/game/hats.cpp): the hat number a figure stores is the game's
  kTfbSpyroTag_Hat_* (Swap Force's executable has the enum, 1 Army ... 45 BirthdayCake), and this
  game names its hat data after it: the picture `<name>_lg` (all 45) and the text `<name>_hat`
  (35 of them; "Kampfhut", then one line per bonus with the game's symbol, shown as the symbol's
  picture and the number, as the game does). Found by hashing the enum's names; GiantsRecomp
  uses the same numbering for its own hat data. Checked with a test copy of Chop Chop given hat
  11: "Zylinder", the top hat, +5 critical hit, +5 armor.
- **One figure folder for every game** (the owner's call: like the real figures next to the
  portal): `Documents\Skylanders\Figures` (portal fork `SharedFiguresDir`), shared with
  SwapForceRecomp and later games. The first start copies the old `Documents\ssarecomp\figures`
  into it and leaves a note there. Verified on a test folder (10 files copied, the recent list
  with them).
- **Repository brought to SwapForceRecomp's level:** GitHub milestones per phase and an issue
  for every step, done ones closed with their result, the open ones as the plan; a play test
  issue for the owner; docs/roadmap.md with issue numbers, docs/README.md, docs/portal.md and
  docs/menus.md; the README's status table.
- **Saves survive a crash in the middle of saving** (SDK fork `fix/save-commit-on-close`, found in
  SwapForceRecomp, where a crash while saving left an empty save): the game saves by recreating its
  package ("Skylanders - Slot 1": create, write, close within 0.1 s), and the old one now waits in
  `<user data>/save-backup/pending/` until the new one is closed, then stays in
  `save-backup/previous/`; a start after a crash in between puts it back. Checked on a test copy:
  both saves log "saving ... anew" and "saved".
- **No crash when B closes the portal menu's "real portal is active" message** (portal fork
  8f56b05, found in SwapForceRecomp with the USB portal).
- **Crash report in the log** (`src/dev/write_watch.cpp`, `InstallCrashReport`, from
  SwapForceRecomp): a real crash logs the guest call chain and registers ("Crash: ...").
- **SDK: vertex data the CPU rewrites in place is uploaded again** (fork `fix/vertex-buffer-cpu-writes`,
  found in SwapForceRecomp, where the second logo movie drew with the first one's texture
  coordinates), and **a rebuilt GPU plugin is copied next to the exe** without a relink (fork
  `fix/stage-gpu-plugin`). Checked: boot with the logo movies, no errors. With the logos not skipped the XPEC logo shows as a small box in the middle of the screen; whether that is the movie's own framing is not checked yet. New RenderDoc script
  `tools/renderdoc/vsout.py` (vertex shader outputs per vertex).

## 2026-10-21: session log (night)

- **Player menu with two players** (portal library, #56 in SwapForceRecomp): Player 1, Player 2
  and "Not playing" (guest users 2 and 3, e.g. a third controller) instead of four player columns;
  left / right moves a controller through the three. Checked by script.
- **Controls page for every device** (#55 / #29): the game's own Xbox 360 controller picture stays
  for Xbox pads; any other pad (PlayStation, Nintendo, a generic one like the Logitech Dual Action),
  and a game without a picture of its own, gets a drawn controller in its layout and with its
  button names. Used with the keyboard (F4, or a key pressed in the menu) the page shows a keyboard
  (QWERTZ in German): a button setting marks its key (F6, F5, F9, F4), the overview every menu key
  and the keys of the keyboard's controller emulation (`keybind_*`) with the button each one
  stands for ("Laufen" on WASD, "A" on Space). Checked by script on both views.
- **Achievements like on the Xbox 360** (#59): an unlocked one pops up in the bottom middle (the
  round icon opens into a dark bar, "Erfolg freigeschaltet", "25G - name", no sound), and the list
  opens with F7 or from F4 > Spiel > Erfolge with a controller (unlocked first with the date,
  totals; up / down, LB / RB, B). Both replace the SDK's own.
- **English checked** (title, portal menu, details, settings) with `--language=english`.
- **Player 2 leaves with RS** (#27): the menu's "Leave the game" presses this game's
  own button for it (`portal_menu_leave_button = "rs"`; Giants and Swap Force keep B). Checked by
  script: the game goes on with player 1 and shows "Drücke A zum Mitspielen" again.
- **No sidekicks in the menu** (#28): they came with Giants (`portal_menu_hidden_categories`).
- **Hat bonuses with their name** (#58): the stats screen's labels (StatsElemetal, StatsArmor,
  StatsCT, StatsSpeed): "Generalsmütze: +7 Kritischer Treffer, +7 Elementar".
- **Gold symbol:** none found in uigameimage.str (the HUD's coin is elsewhere), so the drawn coin
  stays for now.
- **Animations above 30 FPS** (#26): the portal screen's light and sparks step once per frame:
  between two screenshots 0.1 s apart they move 4.0 (mean difference) at 30 FPS and 9.6 uncapped
  (54.6 FPS), the pulse every 0.3 s instead of 0.8 s. `frame_rate_limit=60` gives 30 FPS on this PC
  (a frame takes ~19 ms and waits for the second 60 Hz vblank). The one float 1/30 in the
  executable belongs to another function (82702B28). F4 > Bildrate now says that some effects run
  faster above 30; the default stays 30.
- **A crash under RenderDoc:** with RenderDoc attached (19 FPS) the game crashed 18 s into Chapter 1
  (read of guest 0x368 in sub_826326B8, called from sub_82631098); not seen without RenderDoc.
- **Upgrades in the details view** (#20): every Skylander's starting attacks, basic upgrades, both named paths and the Soul Gem from the game's text table, bought ones marked, the attack icons as "Angriff 1/2/3". The Soul Gem's tile shows the game's own picture (`upgrade<toy id>` in uigameimage.str: 32 pictures, one per Skylander, e.g. Spyro's ground pound, Gill Grunt's anchor; Dark Spyro and the legendary figures show their character's; the owner asked why the tiles had no pictures, 2026-10-21); the other upgrades have none in the game's files and keep an upgrade arrow. The prices are Giants' until this game's own table is found; checked on Chop Chop.

## 2026-10-21: session log (morning)

- **Native 3D picture** (#30, experimental, off by default): the game draws its scene into
  textures of 1120x704 (constants in the code: `sub_829611D8` creates every scene texture, nine
  times 1120x704, seven times 560x352, twice 280x176; one header in `sub_82929EE8`; a 35 x 22
  grid of 32-pixel cells in `sub_828924B8`) and stretches them 14 % wider to 1280x720. Four mid-asm
  hooks put `scene_size` into all of them (src/hooks/scene_size_hook.cpp). The main pass then
  needs more than 2048 EDRAM tiles, so `scene_size` turns on the SDK's 4096-tile EDRAM; the game
  places its surfaces beyond tile 2048 by itself (no EDRAM hooks as in Swap Force). A configured
  1280x720 draws 1264x704: 1 of 6 runs at exactly 1280x720 ended in an abort while the save loaded
  (no log line; cause not found), 0 of 5 at 1264x704. Checked by script in Chapter 1: right
  picture and framing, the stretch's stair steps gone, 86.0 FPS instead of 86.7 (1080p window,
  scale 2, limit 200).
- **The game's fonts in the portal menu** (src/game/game_fonts.cpp, #34): this engine's fonts
  are rom/textures/<name>.fnt (glyph table) and <name>.apk (one 32-bit tiled page); five of them
  (arial, bleeker, lt, ltnob, robotic). The titles in "ltnob", the game's title letters without
  the outline "lt" has, the text in the rounded "bleeker". The table's cell width is the advance,
  fitted on the portal prompt's "Bitte setze einen Skylander" (within 0.9 px per letter); ASCII
  from entry 0, Latin-1 at entry code + 33 with German's ä ö ü ß. Read in 14 ms at start. Checked
  by script: the portal menu's title in the same letters as the game's "Spieler 1:" behind it;
  tabs, names, hints and the hat's "Generalsmütze" in the text font. Fixed the same evening: a
  letter's picture is only its ink's width (the cells overlap the next letter in the page), the
  cell's width only its advance; before, a sliver of the next letter showed after "a", "l", "m"
  and "n" ("auf dem Portal" read "a|uf dem Portal|").
- **Adventure packs (location pieces) in the menu** (#21, 2026-10-21): the library labels the toys
  300-399 as adventure packs; this game names them as its prompts do ("Ortselement" / "Location
  piece", game_text.cpp), the details view says they open a level of their own, and the portal
  check with a magic item and a location piece says "Zu viele Spielzeuge auf dem Portal" like the
  game. Checked by script: Spyro, Ambossregen and Düstergruft listed, Düstergruft as "Ortselement".
  Their pictures are still the menu's symbol (#31).
- **Ultrawide** (src/hooks/ultrawide_hook.cpp, `ultrawide_fov`, on, #22): a window wider than 16:9
  (`resolution`) shows more to the sides instead of black bars, as in the other games. This
  engine has no perspective builder like theirs; its cameras take their aspect from one global,
  the display's (0x82BB45EC, the video mode's width over its height, stored by sub_827F56A0), and
  widen their horizontal FOV with it themselves (Hor+). The hook sets that value to the window's
  aspect; the app turns the letterbox off. Found from the 16:9 floats in the image's data;
  checked by script in a 2560x1080 window: Hugo's cutscene and Chapter 1 keep their proportions
  and show more at both sides; the HUD and the dialogue box are stretched.
- **The HUD for ultrawide** (`ultrawide_hud`, on since 2026-11-28; before that an experimental wide
  layout, off, which showed two notices the game parks left of the 16:9 screen): the HUD pass
  (sub_826828C0) gets a wider orthographic half width and a narrower view rect, which the
  renderer turns into a scissor; in the levels the HUD, the dialogue box and the pause menu sit
  in the middle 16:9 of the window in their own proportions, and what the game lays out beyond
  the 16:9 screen is cut. The pause menu's dimming covers only the middle. The title, the menus
  before it (the level "FrontEnd") and the loading screens stay stretched: they draw no 3D picture,
  so their sides would show the frame's old content (the intro movie's last frame). Checked by
  script at 2560x1080 and 3840x1080: the title, the hub with a figure's arrival, the pause menu,
  Chapter 1 with Hugo's talk, a level change.
- **Movies on ultrawide** (2026-10-21): the logos, the cutscene movies and the figures' movies are
  16:9 Bink movies; while one plays the presenter shows it with black bars at the sides instead of
  stretched (present_use_actual_aspect off and present_letterbox on for that time, not saved).
  Start: BinkOpen's header hook; end: a hook at the start of BinkClose (sub_829EDEB8, called only
  from the game's movie player close). Checked by script in a 2560x1080 window: the XPEC logo
  and the opening movie (Eon) 16:9 in the middle, Hugo's in-game cutscene after it fills the window
  again.

## 2026-10-22: session log (night)

- **Portal library** (83cc22e, 141d32e): the later games' cards say "Fahrzeug", "Sensei", "Falle" and "Serie 2" in the German menu; a plain hat symbol where a game has no hat picture.
- **New issues** for options the other games have: #35 bloom and motion blur strength, #36 the game's controller picture.

## 2026-10-22: later the same night

- **The controls page shows the game's controller picture** (ui/eng/startmenu.str's 360_controller.dds, cut to the pad), #36 closed.
- The settings example's frame rate line says 60 like the default.
- **Settings file read even with a repeated key** (SDK fork 8761248): a key set twice in a table makes the whole TOML file invalid, and the game then ignored every setting in it without a visible error (the error went to a log that didn't exist yet). The SDK now reads such a file with the repeats left out and logs which key was repeated.
- **`--settings_schema=<file>`** (skylanders-portal 4521ced): the game writes its F4 menu's pages with their values and quits before a window opens; the Core of Light launcher shows them as the game's settings and writes into this game's settings file.
- **Figure pictures for the launcher** (skylanders-portal e17786b): while the game runs, every figure picture it reads from the disc goes into `Documents\Skylanders\Pictures\<game>` once, for the launcher's figure library; later the same night (skylanders-portal 6c3c6a3) also the hats it knows (hats.txt, their pictures) and the upgrade trees of the figures in the figure folder; and
(skylanders-portal f571d26) the game's achievement list with the title's own pictures, for the
launcher's achievements screen.
- **Leuchten (Bloom) as an option (F4 > Grafik, #35, off by default):** the game has a bloom pass
  ("Bloom Render", `sub_8289A898` / callback `sub_8289A428`) but leaves its parameter block at 0
  in play, so nothing shows. The hook at the callback's start (0x8289A428) fills the block with a
  threshold of 0.7, the colour of the one scene that sets it and a strength of a quarter per step
  (Schwach 0.5, Mittel 1, Stark 1.5): a glow the game was never tuned with, so Aus is the
  original look. Checked in Chapter 1, the figure standing: the picture's mean brightness 119.9
  off, 125.5 / 129.3 / 132.3 at the three steps, a soft glow on the sunlit path and the sky; the
  first try (threshold 0.4, the full strength) washed the whole ground out orange.
- **Nothing skipped by default** (the owner's choice, 2026-10-22): `skip_intro` is off, the logo
  movies play as on the console; the settings templates say so too.

## 2026-10-23: session log (night)

- **Title music from the disc** for the Core of Light launcher (skylanders-portal 6e5c284,
  rexglue-sdk 63e87be): `--export_title_music=<file.wav>` decodes the track the title screen
  streams (found with a run logging the game's file reads) from XMA2 with the SDK's FFmpeg and
  quits before a window opens, in under a second; each normal start leaves `title_music.wav` in
  the game's picture folder once. Checked: the Wwise stream 205913188 of audio/streaming.pck (62.8 s); identical to FFmpeg 8.1's own decode of the
  track (-63 dB).
- **Leaving the game with the pad:** F4 > Spiel ends with "Spiel beenden" and "Spiel neu
  starten" (both ask, "Nein" first; restart not offered when the launcher started the game; the
  new instance waits for the old one), the player menu is a row on the Portal page, the settings
  menu's buttons have no "Aus" any more (it locked a pad out), "Alle Einstellungen" says it is for
  keyboard and mouse (skylanders-portal 5fff7aa).
- **HD texture packs:** rexglue-sdk 37d3e77 dumps the game's BC1-BC3 textures
  (`texture_dump_dir`) and loads `<hash>.dds` replacements of any size (`texture_replace_dir`);
  a pack in `Documents\Skylanders\Textures\Spyro's Adventure` is used by itself (skylanders-portal 94175f0).
  Checked in Swap Force's hub (see SwapForceRecomp docs/texture-packs.md, #62).
- **F4 > Grafik:** "Schärfe-Stärke" (CAS's additional sharpness) and "Farbverläufe glätten
  (Dithering)", dithering on by default.
- **Installer:** its own AppId (all six shared one); `/NOROM=1` installs without the disc for the
  launcher (the settings file is still written); reasons a silent install stops go into its log.
  Silent install from the owner's ISO, start (German title screen), silent uninstall: checked.
- **Blocky shadows out of the ground fixed (#30):** the game lights the sun only in the 32x32
  tiles it marks in a half-resolution 4x MSAA stencil, chosen on the CPU from one resolve (the
  1120x704 32-bit one at guest 0x19bc0000). Without resolve readback the CPU never saw it.
  `readback_resolve = fast` plus `readback_resolve_addresses = 0x19bc0000` (rexglue-sdk 0bdd909)
  as defaults: smooth shadows for 2.5 % of the frame rate (91.6 -> 89.3 FPS at 2x, uncapped; all
  resolves read back cost 31 %). Found on a copy of the owner's save in the hub with a RenderDoc
  capture and `readback_resolve_log`; the address is the same in Chapter 1 and at scale 1 and 2.

## 2026-10-24: 0.1.0-beta.7 (a colleague's evening on SteamOS)

- **Ultrawide by itself in fullscreen** (skylanders-portal bd1b318): the ultrawide camera and the
  presenter take the aspect from `resolution`, so "Fenstergröße: Automatisch" stayed 16:9 on a
  21:9 screen. `ResolutionFromScreenIfAutomatic`, first thing in OnPreSetup, sets it for the start
  to the primary screen's mode (nothing written; not for the launcher's schema).
- **Window sizes** add 2560x1080 and 3440x1440 (21:9), 3840x1600 (24:10) and 5120x1440 (32:9).
- **"Tastatur spielt als"** is greyed and can't be changed while "Tastatur und Maus" is off
  (skylanders-portal 10a00cd, `enabled_by`, also in the schema for Core of Light).

## 2026-10-24: 0.1.0-beta.8

- **Later games' versions in the portal menu's version choice** (skylanders-portal 202b4df): Y on a
  Skylander lists its versions from the later games too (Spyro in Spyro's Adventure: Series 2 and
  3, LightCore, Eon's Elite; the game plays them by their id as its own; the owner's wish). The
  tabs stay this game's own; "Figuren späterer Spiele" now only adds the later games' tabs.
- Ultrawide checked in a 2560x1080 window from the title to the first menus in Spyro's Adventure,
  Giants, Swap Force, SuperChargers and Imaginators (menus centred, nothing stretched, movies with
  bars); Trap Team's window couldn't be captured here (black at 16:9 too), so not by picture.

## 2026-10-24: 0.1.0-beta.9

- **60 FPS that really are 60** (a colleague saw 30 although 60 was set): the game waits for the
  next vblank after each frame, and at frame_rate_limit 60 the SDK's guest vblank ran at 60 Hz, so
  a frame of about 19 ms waited for the second one: 30.0 FPS in Chapter 1 here. The SDK's new
  guest_vblank_rate (rexglue-sdk fix/guest-vblank-rate) runs it at 240 Hz in this game
  (ssarecomp_app.h), frame_rate_limit still caps the rate: 57.0 FPS in the same scene.
- **One data folder for every game** (the owner's call; skylanders-portal data_folder.h): the saves,
  achievements and shader cache are in `Documents\Skylanders\Spyro's Adventure` now, next to Figures and
  Pictures, or in the folder picked in Core of Light (`%APPDATA%\Skylanders\data-folder.txt`). The
  first start copies the old `Documents\ssarecomp` there (complete or not at all) and leaves a
  note in it; Core of Light asks before the old folder goes. `--user_data_root` works as before.
- **Keyboard keys changeable in F4** (SwapForceRecomp #63): a "Tastatur" page after "Steuerung", a
  row per controller button; A and then the key. Y also saves with a German keyboard now (the
  menu reads keys by their US place, where that key is Z).
- The portal menu's Portal of Power: a band of light round its side, ridges on the rim, rings of
  light running out over the floor (SwapForceRecomp #57).
- Checked: every game boots to its first menus on fresh scratch data with the new data folder
  code (with --user_data_root, so the copy itself was checked in the launcher on a scratch
  Documents).

## 2026-10-24: after 0.1.0-beta.9

- **Blocky shadows with "Natives 3D-Bild" (#38):** the #30 fix reads back one resolve (0x19bc0000);
  with scene_size the same resolve lands at 0x19a80000 (found with readback_resolve_log, same order
  of resolves in both modes), so both are in readback_resolve_addresses now. For the owner to look at
  in Chapter 1 (grass by the pillars, the vase). A chosen 4x texture filter stays 4x (lib 23be5f2).

## 2026-10-25: 0.2.0-beta.1

- **No blocky shadows with the native 3D picture either** (#38): its shadow resolve sits at
  0x19a80000, next to the one without it; `readback_resolve_addresses` takes both.
- **Portal menu, companions by game** (skylanders-portal 2278b99): what goes on next to a player's
  Skylander now depends on the game (sidekicks up to Swap Force, traps in Trap Team, vehicles from
  SuperChargers on). Here the sidekicks behave as before.
- **Mouse wheel in the menus** (SwapForceRecomp #65; skylanders-portal ccc7009): F4's rows, the
  portal menu's cards and its variant list scroll a row per notch; the chosen row stays, and the view
  follows it again once the keys or the pad move it.
- **A chosen 4x texture filter stays 4x** (Core of Light #21, a colleague's report and fix;
  skylanders-portal 23be5f2): 4x is the SDK's own default, so it counted as unset and became 16x.

## 2026-10-25: 0.2.0-beta.2

- The setup's version for what came since 0.2.0-beta.1: in every game: the portal overview (Back + Y / F5: what is on the portal, taken off one by one without lifting the
  Skylander) and F4 > Controller (button jobs, vibration strength per player; not yet tried with a
  real controller), skylanders-portal f2c4940 / 6e96c16; an A press right after the menu opened by
  itself no longer picks a figure (SwapForceRecomp #72); one bad command-line option no longer drops
  the others (rexglue-sdk 605000d).

## 2026-10-25: afternoon (after 0.2.0-beta.2)

- **"Dieser Skylander braucht eine Pause"** (its text hash 0x8F980361, the portal prompt watch's
  text check): opens player 1's menu and marks the Skylander tired.
- **The single upgrade pictures** (#39): every character archive has its own `<prefix>_primary`,
  `_secondary`, `_up1` ... `_up4`, `_up5a` ... `_up7b` and `_up8` (prefix = the strip's name before
  "upgrades"); the starting attacks and the basic upgrades now show those. Checked with Chop Chop:
  every row of the tree has its picture.
- **The portal overview holds the game** while it is open (rexglue-sdk adf2a90, a frame gate in
  VdSwap: the guest waits before handing over its next frame while the menus keep drawing;
  skylanders-portal ab11cbc). It closes when the portal menu opens and after a vehicle is taken
  off there (the game's next request took the Skylander off with the same A, SuperChargersRecomp).
  Its cards stand just above the portal, and the portal's band of light goes all the way round.
- **Tired Skylanders** (skylanders-portal `PlayerSkylanderTired`): when the game says a player's
  Skylander is out of health, the menu opens and that figure gets a red cross until it has been on
  the portal a while again (a new level). It stays pickable, so a wrong guess can't lock a figure.
- **A hat shows only in a game that knows it** (Enigma's SuperChargers hat showed as "Hut Nr. 269").
- **F4 opens on "Spiel"**, which now has the game's **volume** (0-100 %, SwapForceRecomp #68) and
  the **frame rate display** (the SDK's F3 window, Core of Light #28). **F4 > Tastatur** names each
  key as this PC's keyboard prints it ("Ö / Leertaste", "Umschalt+Pfeil hoch") and has "Alle
  Tasten zurücksetzen" (SwapForceRecomp #66). skylanders-portal 218defd.
- The "who's talking" circle sits higher, above the game's health bar.
- **Settings descriptions broken into lines** (SwapForceRecomp #69): one line on what a setting does,
  the choices on lines of their own, notes ("Kostet ...", "Braucht D3D12") after a blank line;
  the same wording in every game where the setting is the same. The Back + Y row is called
  "Portal-Übersicht" now (it opens the portal overview since skylanders-portal f2c4940).
  skylanders-portal 2a97055.
- F4 > Bildrate says that a few effects (the shine over "Drücke Start", the portal screen's light)
  run faster above 30 (#26; the owner saw the title's shine flicker, 2026-10-25).
- **Hints in the pad's own buttons** (Core of Light #29, skylanders-portal 39ab210): after a press on a
  PlayStation pad the menus' hints show its symbols and L1 / R1 / Options, on a Nintendo pad its
  letters in their places and L / R / ZL / ZR / +; Xbox-like pads stay as they were.
- **A guard against a crash at the start of a new game** (#32): one test run of three crashed about
  40 s in (resolution scale 1, no RenderDoc), a read of guest 0x4 in sub_822895E0 with r3 = 0.
  That function walks a list of game objects from the node in r3; its caller sub_82631098 passes a
  manager's member (+840) that can still be 0, the same caller as the RenderDoc crash in #32. A
  mid-asm hook at its start returns at once when r3 is 0 and leaves the list's sentinel as the
  current node, so the caller's loop ends too (src/hooks/object_list_guard_hook.cpp). Three more
  runs didn't crash, but the guard didn't fire in them either, so the crash it is for wasn't seen
  again yet; it logs "Object list: ... skipped" when it does.
- **The "second layer" round objects** (the owner, 2026-10-25): seen in test captures only at
  resolution scale 2 and 3 (dark and light outlines at the edges of mushrooms and rocks against the
  sky), not at 1, so it comes from the resolution scaling; the cause isn't found yet.
- **#32's crash itself guarded, and figure changes with an HD pack without the stutter** (the owner,
  2026-10-25: "selecting a figure lags a lot and hangs oddly, again and again"): his log shows about
  100 HD textures loaded in the seconds after a figure goes on, and the SDK read each replacement
  byte by byte on the GPU thread (rexglue-sdk ce9dbb6 reads it in one go: about 2 ms each now).
  With the HD pack a test run also hit #32's crash (a read of guest 0x368, sub_826326B8 from
  sub_82631098): the tree node in 0x82BB4F4C was 0 while the game ran slowly. A second mid-asm hook
  at sub_82631098's start returns when it is 0. The next run with the pack didn't crash.

## 2026-10-25: 0.2.0-beta.3

- The setup's version for what came since the last one: the single upgrade pictures (#39) and two guards for #32's crash. Also in every game: the portal overview holds the game while open, a Skylander out of health gets the menu and a red cross, hats only where the game knows them, F4 opens on "Spiel" with volume and frame rate rows, key names as the keyboard prints them and a reset row, descriptions in short lines, hints in a PlayStation or Nintendo pad's own buttons, and figure changes with an HD pack without the stutter (skylanders-portal 39ab210, rexglue-sdk ce9dbb6).

## 2026-10-26: 0.2.0-beta.4

- The setup's version for what came since the last one: the menu pictures load in one read (85 to 18 ms). Also in every game: no crash at start when the window moves to another monitor (rexglue-sdk 07f1106), and the portal menu no longer lifts a Skylander the game is still loading from the portal (skylanders-portal d4ce7b6).

## 2026-10-26: night

- rexglue-sdk 90f3bad: an XMA input counts as used up only once its output is out (the cut-off ends of Trap Team's portal lines, TrapTeamRecomp #15). Checked here: Chapter 1's spoken cutscene (Flynn, then Hugo) still plays through to Spyro's arrival.
- skylanders-portal 8cbf30d: the picture cache also leaves the game's element symbols for the launcher's figure library (SkylandersCoreOfLight #38). Checked: all eight.

## 2026-10-26: 0.2.0-beta.5

- The setup's version for what came since the last one: In every game: a sound the game stops right at its end keeps its last 1024 samples (rexglue-sdk 90f3bad), and the game leaves its element symbols for the launcher (skylanders-portal 8cbf30d).

## 2026-10-27: night

- **No more ghost outline round close objects at resolution scale 2 and up** (#40). The depth-of-field composite turns the pixel position into a texture coordinate the D3D9 way, (position + 0.5) / size; with the SDK's corner position it read the scene, its depth and the blur one host pixel off (1.5 at scale 3), so foreground edges picked up the blurred background's colour. rexglue-sdk 5201aa3 adds draw_resolution_scaled_pixel_position_centered (each host pixel's centre), and the game turns it on in OnPostSetup unless it was set. Measured in a RenderDoc capture of the Chapter 1 cutscene at scale 2: the composite's output one host pixel up-left of its input before, on it after (mean difference 0.4 of 255); the downsample before it was exact both times (checked against a CPU version). The title screen lines up with scale 1 either way.

## 2026-10-27: 0.2.0-beta.6

- The setup's version for what came since the last one: no more ghost outline round close objects at resolution scale 2 and up (#40, rexglue-sdk 5201aa3).

## 2026-10-27: shadows, start-up

- **Softer shadows and blur at resolution scale 2 and up** (ImaginatorsRecomp #12): skylanders-portal afba1dd sets draw_resolution_scaled_texture_offsets = false unless it was set. The SDK divided texture fetch offsets by the resolution scale, so the games' fixed blur kernels (the shadow mask's 9-tap blur, bloom) shrank with the scale. Compared here at scale 2, on and off: the shadow under a character in the Chapter 1 cutscene a little softer. Scale 1 is the same either way.
- **A start-up crash less** (rexglue-sdk 807af87): SDL's audio subsystem starts on the UI thread before the game's audio driver asks for it. Started from the audio thread it could race SDL_UpdateAudio in the UI thread's event pump and end in exception C0000264 (once in Trap Team, 2026-10-27).

## 2026-10-27: 0.2.0-beta.7

- The setup's version for what came since the last one: softer shadows and blur at resolution scale 2 and up (texture fetch offsets in the console's texels, skylanders-portal afba1dd) and SDL's audio started on the UI thread against a rare start-up crash (rexglue-sdk 807af87).

## 2026-10-27: shared libraries

- SDK 7be1eb2: two upstream fixes (kernel objects freed again, saved-game results checked properly) and resolved memory read back on request.

## 2026-10-27: shared libraries

- SDK 642311f: menus over a held game (the portal overview) present at the frame cap instead of every 100 ms: no more 10 FPS stutter in the overview.

## 2026-10-27: 0.3.0-beta.1

- The setup's version for what came since the last one: one version for all six games from now on; the portal overview (Back + Y, F5) runs smoothly while it holds the game (rexglue-sdk 642311f), and two upstream SDK fixes: kernel objects freed again, saved-game results checked properly (rexglue-sdk 4a34314, 3cb725a).

## 2026-10-28: shared libraries

- SDK cf59726: the XMA "no bits to copy" line is debug only now; library 433cb9f: the crash report also logs where the SDK's fatal errors happen (SSARecomp #42), and developer tools (pollwatch, the write watch works in Trap Team).

## 2026-10-28: shared libraries

- SDK 88d6730: cheaper register writes on the GPU thread (Spyro's Adventure Chapter 1: 51-55 -> 60 FPS at 1080p, frame cap off).

## 2026-10-28: 0.3.0-beta.2

- The setup's version for what came since the last one: the GPU thread writes registers more cheaply (rexglue-sdk 88d6730: Spyro's Adventure's Chapter 1 51-55 -> 60 FPS at 1080p), the crash report also says where the SDK's fatal errors happen (skylanders-portal 433cb9f, SSARecomp #42), and the XMA "no bits to copy" line is debug only (rexglue-sdk 7d147fe).

## 2026-10-28: 0.3.0-beta.3

- The setup's version for what came since the last one: setjmp/longjmp are wired up for codegen, so an error the game catches no longer runs into exit() and a crash (SSARecomp #42, Oilspill Island)

## 2026-10-28: 0.3.0-beta.4

- The setup's version for what came since the last one: an XMA sound stream stuck past the end of its buffer goes on (ImaginatorsRecomp #16), who a trap holds in the portal menu (TrapTeamRecomp #17), the log's Where lines (Spyro's Adventure)

## 2026-10-29: shared libraries

- SDK 86a0e8e: the audio queue follows the device's buffer, a warning when sound runs dry

## 2026-10-29: 0.3.0-beta.5

- The setup's version for what came since the last one: 0.3.0-beta.5: the audio queue follows the device's buffer

## 2026-10-29: shared libraries

- SDK 6430f40: the sound-ran-dry warning from 10 a minute on

## 2026-10-29: 0.3.0-beta.6

- The setup's version for what came since the last one: 0.3.0-beta.6: the log's "Where:" line (level and player 1's place) in Swap Force, SuperChargers and Imaginators; the SDK tells the game's code which files it opens

## 2026-10-30: shared libraries

- portable data next to Core of Light (#47); the portal menu says which Skylander the game wants back

## 2026-10-30: shared libraries

- The log keeps your user name, user folder and PC name out, and its first line names the game's version and build and the machine; less work per draw on the graphics thread.

## 2026-10-30: 0.3.0-beta.7

- The setup's version for what came since the last one: smoother where the graphics thread is the limit, no user name, user folder or PC name in the log, and its first line names the version, the build and the machine

## 2026-10-31: shared libraries

- Smooth shadow edges at resolution scale 2; the Discord status's text in the log

## 2026-10-31: 0.3.0-beta.8

- The setup's version for what came since the last one: a Discord status (off unless you switch it on, F4 > Game), smooth shadow edges at resolution scale 2 and above, a little less work per draw

## 2026-10-31: shared libraries

- Water ripples where a Skylander wades are smooth at resolution scale 2 and above (they were grainy)

## 2026-10-31: shared libraries

- Files the game overwrites are cut short in place instead of deleted and made anew: safer on exFAT/FAT drives such as USB sticks (portable data).

## 2026-10-31: 0.3.0-beta.9

- The setup's version for what came since the last one: files overwritten in place (safer on USB sticks), a profile-guided build (faster where the CPU is the limit)

## 2026-10-31: shared libraries

- The FidelityFX library is built into each build folder (a test build's could end up in another one).

## 2026-10-31: Other pressings

- The disc check also compares the code: another pressing with the same code (another language set) runs too, and a refused disc's message names its title, region and hash.

## 2026-10-31: 0.4.0-beta.1

- The setup's version for what came since the last one: Another pressing of the disc with the same code (another European language set) runs too, and the setup's message for a refused disc names its title, region and hash.

## 2026-11-01: 0.4.0-beta.2

- The setup's version for what came since the last one: 0.4.0-beta.2: level music layers switch again (SC/SF/IM), setups extract ISOs without the VC++ runtime, Extras page, menus smooth over loading, pipeline and AMD fixes

## 2026-11-01: shared libraries

- SDK: outdated texture bindings reload only when used, unchanged register writes skipped

## 2026-11-01: 0.4.0-beta.3

- The setup's version for what came since the last one: A bit faster renderer (unchanged shader constants skipped, only changed textures reloaded); Trap Team also gets the villain time cheat (#18)

## 2026-11-03: shared libraries

- Xbox 360 portal over WinUSB: each read can hold two 32-byte frames (the portal sends full packets), each now goes to the game; the first 12 commands are logged (TrapTeamRecomp #19)

## 2026-11-03: 0.4.0-beta.6

- The setup's version for what came since the last one: Xbox 360 portal: every frame of a WinUSB read reaches the game (TrapTeamRecomp #19)

## 2026-11-03: shared libraries

- Quick swap: portal_quick_swap_buttons (Back+X) / bind_portal_quick_swap (F2) put the newest Recent entry not on the portal back on without the menu; Xbox 360 portal commands padded to 32 bytes, pipes reset on open (TrapTeamRecomp #19)

## 2026-11-03: 0.4.0-beta.7

- The setup's version for what came since the last one: Quick swap (Back+X / F2) and the Xbox 360 portal's third try (TrapTeamRecomp #19)

## 2026-11-03: shared libraries

- Xbox 360 portal: overlapped reads and writes, the first 12 commands' write results logged (TrapTeamRecomp #19)

## 2026-11-03: 0.4.0-beta.8

- The setup's version for what came since the last one: Xbox 360 portal fourth try (TrapTeamRecomp #19)

## 2026-11-03: shared libraries

- Xbox 360 portal: every endpoint logged at open, every non-status reply logged (TrapTeamRecomp #19)

## 2026-11-03: 0.4.1-beta.1

- The setup's version for what came since the last one: Xbox 360 portal diagnostics (TrapTeamRecomp #19); Trap Team's Traptanium boost cheat reaches the others' bundle

## 2026-11-03: shared libraries

- The Xbox 360 portal gets the game's frames as they are again, no longer padded to 32 bytes (TrapTeamRecomp #19); Extras > Full gold, shared (SkylandersCoreOfLight #48).

## 2026-11-03: 0.4.1-beta.2

- The setup's version for what came since the last one: the Xbox 360 portal gets the game's frames as they are (TrapTeamRecomp #19), Extras > Full gold (SkylandersCoreOfLight #48).

## 2026-11-03: shared libraries

- The command processor checks the shared memory's valid pages before taking a lock every draw asked for: Spyro's Adventure Level 6 52.8-56.8 -> 59.6-62.8 FPS uncapped, Level 36 +4 %.

## 2026-11-03: 0.4.1-beta.3

- The setup's version for what came since the last one: the graphics command thread no longer waits for a lock on almost every draw (up to 12 % more FPS where the CPU is the limit).

## 2026-11-03: shared libraries

- GPU commands are replayed and submitted on a thread of their own (SDK ec3bdbf): Spyro's Adventure Level 36 about +6 % FPS where the CPU is the limit

## 2026-11-03: shared libraries

- Direct resolve (SDK 45280bf): most copies from the emulated render memory skip the dump, +3-4 % FPS at scale 2; Extras > Show cheats (lib f4e72e1)

## 2026-11-03: shared libraries

- Render target updates of unchanged draws skip the lookups and EDRAM ownership walks (SDK ef9c6f9): Spyro's Adventure Level 36 about +4 % FPS where the CPU is the limit

## 2026-11-03: 0.4.1-beta.6

- The setup's version for what came since the last one: Less CPU work per draw: render target updates of unchanged draws are skipped (about +4 % FPS where the CPU is the limit)

## 2026-11-04: shared libraries

- Draws wait up to 4 ms per frame for a shader pipeline still being created instead of being skipped (SDK 9e359ad): far fewer objects missing for a frame the first time they show

## 2026-11-04: 0.4.1-beta.7

- The setup's version for what came since the last one: Fewer objects missing for a moment the first time they show (draws wait briefly for new shaders)

## 2026-11-04: shared libraries

- Full-screen passes that overwrite whole tile rows no longer get the old EDRAM contents transferred in first (SDK 36d9239): about 1 % more FPS at scale 2 in Trap Team

## 2026-11-04: 0.4.1-beta.8

- The setup's version for what came since the last one: Less copying before full-screen passes (about 1 % more FPS at 2x in Trap Team)

## 2026-11-04: shared libraries

- Overwritten-transfer skip also for full-screen triangles drawn with culling on (SDK 463a021): SuperChargers +1.5 %, Imaginators +0.7 % at scale 2; the portal menu says why the Imaginators tab is empty (lib 6424139, ImaginatorsRecomp #17)

## 2026-11-04: 0.4.1-beta.9

- The setup's version for what came since the last one: Less copying before full-screen passes in SuperChargers and Imaginators too; the portal menu explains the missing Imaginators toys

## 2026-11-04: shared libraries

- Overwritten-transfer skip also for full-screen rectangle lists (SDK c7d8aba): with the skip on vs off at scale 2, Swap Force +2.8 %, Trap Team +1.8 %

## 2026-11-04: 0.4.2-beta.1

- The setup's version for what came since the last one: Less copying before full-screen passes drawn as rectangles (Swap Force, Trap Team)

## 2026-11-04: shared libraries

- No wait at the swap for the submit thread (SDK 00bf733): Spyro's Adventure l036 61.6 -> 68.5 FPS where the CPU is the limit

## 2026-11-04: 0.4.2-beta.2

- The setup's version for what came since the last one: No more waiting at the end of each frame (Spyro's Adventure about 11 % faster where the CPU is the limit)

## 2026-11-04: shared libraries

- Less CPU work per frame (SDK 0ddcfc4: logger asked once per primary buffer, texture extents cached at a scale): Spyro's Adventure l036 68.2 -> 70.8 FPS

## 2026-11-04: 0.4.2-beta.3

- The setup's version for what came since the last one: A bit less CPU work per frame (Spyro's Adventure about 4 % faster where the CPU is the limit)

## 2026-11-05: shared libraries

- Far fewer copies to the graphics card (SDK fa164f6, clear_memory_page_state off as in Xenia): hubs at scale 2 +9 to +37 %, SuperChargers GPU-bound; Imaginators: every crystal and chest file in the portal menu (portal feee2f5, ImaginatorsRecomp #18)

## 2026-11-05: 0.4.2-beta.4

- The setup's version for what came since the last one: Far fewer copies to the graphics card (the hubs 9 to 37 % faster where the CPU is the limit); Imaginators: every crystal and chest file in the portal menu (#18)

## 2026-11-05: boot crash guard

- A rare crash at boot, about half a second into the FrontEnd loading screen (3 in about 330 boots at scale 2 on the devkit build): the loading screen thread's pass (sub_827F9298) updates every animation of the manager while other threads update some of the same ones, through sub_82684878 and single animations through sub_826822D8; the game has no lock there. Two crashed in sub_826810A0 on the loading thread (it clears an animation's +628 itself, so it ran on two threads at once), one in sub_8289EA20 under sub_82684878 on the main thread. src/hooks/anim_race_guard_hook.cpp keeps them apart without a lock: the pass waits until no other thread is in sub_82684878, sub_82684AB0, sub_82682548 or sub_826822D8 (skips after 250 ms), another thread starting one while a pass wants to run waits for it (at most 50 ms); anim_race_guard = false turns it off. A first version that guarded only sub_82684878 still crashed once in 200 boots; with all four, 200 boots without a crash, every one with the other threads in sub_82684878 3 times and sub_826822D8 once during that loading screen, no pass skipped. sub_826822D8 runs for every animation in every frame: with an atomic add per call the guard cost about 0.5 % FPS (Level_036 84.3 -> 83.8), so the other threads now mark themselves with plain stores in their own cache line and the loading thread calls FlushProcessWriteBuffers once per pass: Level_036 84.4 / 85.1, Level_006 94.8 / 94.9 off / on (3 clean pairs), and again 200 boots without a crash

## 2026-11-05: shared libraries

- Less CPU work per draw (SDK a0fa267: render state register blocks stored in one go, the scaled resolve answer kept per texture): Spyro's Adventure Level_036 80.8 -> 84.3, Level_006 91.1 -> 94.8 FPS at scale 2; the dev kit's shot <name> full (portal 0599229)

## 2026-11-05: 0.4.2-beta.5

- The setup's version for what came since the last one: Less CPU work per draw (about 4 % faster where the CPU is the limit); a rare crash at boot fixed; the setup starts at 1x on weak graphics cards

## 2026-11-06: shared libraries

- Fewer copies into depth buffers at higher resolutions (SDK 20dd8d1, transfer_skip_overwritten_depth): hubs at scale 2 Trap Team 109.7 -> 112.1, Swap Force 115.8 -> 117.4, Imaginators 122.0 -> 123.3 FPS; the shared Extras rows can be cheats with options (gold and XP multipliers, portal 7be41de)

## 2026-11-06: 0.4.2-beta.6

- The setup's version for what came since the last one: Fewer copies into depth buffers at higher resolutions (Trap Team about 2 % faster at 2x); Swap Force, SuperChargers and Imaginators: always crit, elemental power everywhere, gold and XP multipliers as cheats

## 2026-11-06: shared libraries

- Fewer copies before narrow full-screen passes at higher resolutions (SDK b23e3f8, transfer_skip_overwritten_partial): hubs at scale 2 Swap Force 119.4 -> 120.4, Trap Team 112.1 -> 112.5, Imaginators 123.2 -> 123.9 FPS; the RenderDoc dumps tool prints dispatch sizes (portal ffe4030)

## 2026-11-06: 0.4.2-beta.7

- The setup's version for what came since the last one: Fewer copies before narrow full-screen passes at higher resolutions (Swap Force about 1 % faster at 2x); Trap Team: always crit and elemental power everywhere as cheats

## 2026-11-06: gold and XP multipliers

- Extras: gold and XP multipliers (x2 to x10, the rows from skylanders-portal, behind Show cheats; CoL #48). Spyro's Adventure keeps gold and XP as properties of the player's data, keyed by the zlib CRC32 of their lower-case names (crc32("gold") = 0x47A91D51; the total XP is 0xAF511216, 9914 for a level 6 figure, "exp" the XP into the level). Found with the developer kit: full gold made 65000 easy to scan for, which led to the HUD's copy at +0x448 of 0x82C577B4 and from there to the gold property; a write watch on it while Chop Chop picked up coins gave sub_8220CAA8 <- sub_829555B8 <- sub_8275A440, which adds a pickup's gold capped at 65000. Its twin sub_8275A550 adds XP capped at 33000; the pickup handler sub_8273B3D8 calls one or the other by the pickup's type (and adds food to the health itself). src/hooks/multiplier_cheats_hook.cpp scales the amount (r4) at each function's `mr r31,r4`; the caps stay. Kit runs at x10: Oilspill Island 'gold ... (2 -> 20)', the HUD 1727 -> 1747; heroic challenges 0-7 'XP ... (1 -> 10)', all at 60 FPS. The two hooks run only for a pickup, not every frame.

## 2026-11-06: 0.4.2-beta.8

- The setup's version for what came since the last one: Spyro's Adventure: gold and XP multipliers as cheats

## 2026-11-06: always crit and elemental power

- Extras: always crit and elemental power everywhere, behind Show cheats (CoL #48; the last two cheats the other games had). The lux classes' RTTI gave the damage rules' vtables (debug tool ssa_rtti.py): the players' SpyroDamageRule (820AF7E0, slot 0 -> sub_82761F80) rolls 0 to 100 twice, below the hit's crit chance the hit is critical (+50 %), below the target's block chance it is blocked; then, on one of two ways picked by a mode check, the attacker's element is compared with the area's (through the table at 0x82AA5800) or the level's, and a match adds damage * elemental power * 0.01. The enemies' SpyroEnemyDamageRule (sub_82761AF0) has no crit roll. src/hooks/attribute_cheats_hook.cpp: at the crit compare (0x82762084) the roll becomes -1; at each element way's start (0x82762164, 0x8276219C) the area's / level's element becomes 8 ("all") when the attacker has one. Developer kit (TEMP DIAG, heroic challenges 0-3): 12 hits through the roll, all with Chop Chop's chance of 2 % and rolls from 3.9 to 94.8, each made critical; the element way 'element 3 level 9' (undead in a level without one) took the bonus. The hooks run per hit, not per frame.

## 2026-11-06: 0.4.2-beta.9

- The setup's version for what came since the last one: Spyro's Adventure: always crit and elemental power everywhere as cheats

## 2026-11-06: shared libraries

- Settings are read again when the Windows user name has an accent or umlaut (SDK 62929a0); a real portal's traffic goes into the log (lib d48858a).

## 2026-11-06: 0.5.0-beta.1

- The setup's version for what came since the last one: Settings are read again with an accent or umlaut in the Windows user name; portal traffic in the log.

## 2026-11-06: shared libraries

- Any movie can be skipped with a button (Start; F4 > Game), and the settings texts read better.

## 2026-11-07: 0.5.0-beta.2

- The setup's version for what came since the last one: Any movie can be skipped with a button (Start; F4 > Game); clearer settings texts.

## 2026-11-07: shared libraries

- Raising the frame rate in F4 takes effect at once (it needed a restart).

## 2026-11-07: shared libraries

- Portal menu, Recent tab: R3 pins a figure on top, L3 removes it (keyboard F and Delete).

## 2026-11-07: 0.5.0-beta.3

- The setup's version for what came since the last one: Raising the frame rate in F4 takes effect at once; Recent tab: pin and remove figures.

## 2026-11-07: shared libraries

- 2026-11-07: release bundle: frame rate in F4, Recent pins, Enter no longer opens the pause menu, DS4Windows twin left out, idle cursor, Discord on by default.

## 2026-11-08: shared libraries

- 2026-11-08: SDK 3395338: HD texture files load in the background, Intel Arc takes the faster render target path.

## 2026-11-08: shared libraries

- The portal fixes from Core of Light #58 and #60: a portal on the WinUSB driver (set up for Dolphin or Cemu) is found, the portal menu says when no real portal is found, F4 > Portal shows the mode when Core of Light started the game, and TheBiemGamer's six portal bugs (figure names outside the code page, dumps, replugging, one file in one slot, failed saves, swaps). skylanders-portal 6f272ee.

## 2026-11-08: shared libraries

- Hybrid mode (Automatic) with a real portal (Core of Light #62, TheBiemGamer): a portal that misses the activate right after it is plugged in is set up again, a stale status no longer starts a read too early, Trap Team's J and L lights reach the real portal, and a toy whose backup file is already on the portal through the menu is left out with a message. skylanders-portal 214aed4.

## 2026-11-09: graphics

- More FPS where the graphics card is the limit: the console's 4x clears run at the sample count of the picture they clear, and a resolve copies its result straight into the textures that view it (6 to 13 % at 3x resolution). gpu_msaa_fill_at_1x = false and gpu_native_resolves = false go back. SDK 4c8f3b3.

## 2026-11-09: 0.5.0-beta.5

- The setup's version for what came since the last one: a real portal used by itself (Automatic), the Xbox 360 portal and portals on the WinUSB driver found, TheBiemGamer's portal fixes (Core of Light #60, #62), and more FPS where the graphics card is the limit (4x clears at their picture's sample count, resolves straight into the textures).

## 2026-11-09: shared libraries

- Sound output setting: Stereo for headphones on a 5.1/7.1 output (movie voices on the center channel were lost, Core of Light #61)

## 2026-11-11: shared libraries

- SDK 9e32a59: the resolution scale threshold, direct resolves from depth, integer and full-format colour targets, lazy resolve copies on by default (also at 1x). skylanders-portal 5bbc6f3: missing language folder check (Core of Light #64), portal_audio = pc (#67), older portals light up in the newer games, quicker swaps and the menu lock with a real portal (TrapTeamRecomp #22), the Monitor row (#75).

## 2026-11-11: 0.5.0-beta.6

- The setup's version for what came since the last one: more FPS where the graphics card is the limit (small render targets at 1x, direct resolves, lazy copies, native surfaces), the native 3D picture and Automatic sharpening (FSR 1 when enlarging) by default, As on the console in the presets (Core of Light #72), the Monitor row (#75), older portals light up, quicker swaps and the menu lock with a real portal (TrapTeamRecomp #22), Nederlands (#68), a missing language folder named instead of a frozen title screen (#64).

## 2026-11-12: what's tested, for the README

The README's "What's tested" table (bundle/next4). Story sweep with the developer kit the night before: all 28 story
levels loaded, none failed, pictures alike to the night before. Smoke (the save route and the menus) on D3D12 and on
Vulkan with the SDK's native-surfaces fix (Core of Light #76): both ok. The other rows come from the entries
above and docs/roadmap.md.

## 2026-11-18: shared libraries

- The menus' stone frame and nicer settings rows; controller in the background with real pads.

## 2026-11-19: shared libraries

- On Vulkan at a resolution scale above 1 the depth-of-field no longer reads a pixel off (a haze round the characters).
- On Vulkan, depth a shader writes itself into a float24 depth target is no longer twice too large (Imaginators' hub light cone was missing).

## 2026-11-20: sidekicks

- The sidekicks (Gill Runt, Terrabite, Trigger Snappy, Whisper Elf) are back in the portal menu (Core of Light #114): this game takes them as companions that walk along with the Skylander on the portal, not on their own. #28 had hidden them.

## 2026-11-20: shared libraries

- Laytonator2's PlayStation button prompts (Core of Light #112).

## 2026-11-21: shared libraries

- Spyro's Adventure's key gate prompt (Core of Light #112), Series 2 Double Trouble (#117).

## 2026-11-21: the Russian language on the supported build

- The Russian text, fonts and voices import into the supported 0.0.0.2 data without the 0.0.0.4
  executable. `tools/add_russian_language.py` shifts the Russian strings to the Latin-1 codepoints
  the 0.0.0.2 renderer knows and copies the Russian font's 64-glyph Cyrillic block into the
  Latin-1 slots. The guest reads the shifted `global.lxb`; the port reads the unshifted
  `global.port.lxb`. Title, autosave notices, a new game into Level_027, the Russian `Skip` prompt
  and a load from Continue are Russian; the port's status line reads `Расколотый остров`; 0
  trouble. The 7 Russian-only keys and the Latin-1 accents are the limits
  (docs/game/russian-language-import.md).

## 2026-11-23: shared libraries

- Vehicles' elements (CoL #56), Linux arm64 recipe (lib PR #2), the XEX image check at start-up (CoL #118), discs with other code refused (CoL #135), real portals on Linux (CoL #128), Trap Team portal speaker in Automatic (CoL #137).

## 2026-11-21: free camera

- An optional free camera (`free_camera`, off by default; docs/free-camera.md): left trigger + right stick click cycles the game's camera, a third-person camera and a turned camera (left trigger + right stick, or the right mouse button). Tested on Windows in the hub and the first levels; the wall, ground and invisible-wall handling, the hand-back in talks, cutscenes and level changes, and the stick turning were checked live.

## 2026-11-23: shared libraries

- F10's Save to config writes only your own choices; the games' own defaults stay out of the settings file.

## 2026-11-23: shared libraries

- Figure files ending .dmp show up in the portal menu (Core of Light Discussions #79); F4 > Mods lists the mods when Core of Light started the game (Wheels56).

## 2026-11-24: shared libraries

- Automatic reads a newly placed real figure first (SF #42).

## 2026-11-25: shared libraries

- Stereo by default, Linux start crash (/dev/shm) fixed, Linux reports private, portal driver hint, HID speaker test switch, CAS/FSR 1 on Linux.

## 2026-11-26: shared libraries

- Real portal lights during reads, off on closing, light log lines; Linux waits on time; swapper half from the menu.

## 2026-11-27: shared libraries

- The fast graphics card on laptops with two; Traptanium speaker on Windows' HID driver splits its packets by itself.

## 2026-11-28: shared libraries

- The portal menu next to a real swapper half; the trap light's log; Vulkan's card pick by kind.

## 2026-11-29: shared libraries

- All six: SDK fixes from upstream (fewer hitches while shaders build on D3D12, a crash with protected memory pages, XMA music loops, textures the game changed before they were watched) and controllers: the game hears when one comes or goes, and 'press A to join' takes any controller's A.

## 2026-11-30: shared libraries

- Subspace mode (Core of Light #71): start with the game's starters, a Soul Gem frees its Skylander, the others come with first level finishes; one run across all six games.

## 2026-11-30: shared libraries

- Soul Gem run: earlier games' starters stay free; Cheats pause achievements (option, on by default); the FPS display shows only the frame rate; a plain dcbz clears the whole 128-byte cache line, as on the console; the co-op network pad (harmless without the co-op add-on).

## 2026-12-01: shared libraries

- Faster on the CPU: the recompiled code no longer takes a global lock for every atomic operation; the hybrid portal logs every light command (Core of Light #153).

## 2026-12-01: shared libraries

- Frame rate details (min/avg/max) under the FPS display; data folders with non-English letters work from settings; fresh PGO profiles.

## 2026-12-02: shared libraries

- Soul Gem run: the Minis and Imaginators' Kaos start locked, every Imaginators Soul Gem frees its own Sensei; the Kaos element in the portal menu; Spyro's Adventure: Russian text import.

## 2026-12-04: shared libraries

- All six: less CPU use (a waiting game thread naps instead of spinning; PR #4's GPU thread changes).

## 2026-12-04: shared libraries

- SSA: a third player (experimental, off by default). TT: the Wii U trap light follows the villain's voice.

## 2026-12-05: shared libraries

- Unreleased figures in Create where the game has their data (Giants, Swap Force, Trap Team, SuperChargers; Imaginators from your own files). SSA: players 1 and 2 can't leave player 3 behind. SDK: upstream memory race fix.

## 2026-12-06: shared libraries

- Spyro's Adventure's chase figures in Create; the log says why a figure file wasn't placed; a Trap Team portal's speaker no longer drops to the PC; player 3's ring in the world and a gather button (Spyro's Adventure); automatic button prompts follow the controller used last; button combinations pressed at once no longer reach the game.

## 2026-12-07: shared libraries

- no game input while the name box is open; less CPU at a frame cap on Windows; the FPS and GPU wait lines for the whole run

## 2026-12-08: shared libraries

- player 3's own nickname; no portal check over the game's join screen

## 2026-12-08: shared libraries

- player 3 joins with A (SSA); Soul Gems for Core of Light

## 2026-12-09: shared libraries

- Soul Gems page in the game's achievements list

## 2026-12-09: shared libraries

- Player 3's panel and ring in the game's own look

## 2026-12-09: four players (feat/four-players)

- A fourth player behind the "Fourth player" setting (needs Third player, restart): his own controller (the third
  pad), panel on the game's second HUD, Players menu column, spawn, Gather, rest after a death, the arena sit-out.
  Kit runs (ssa_p4_join, ssa_p4_death, ssa_p4_magic, ssa_p4_gate5/6): he joins with A, magic items and adventure
  packs don't wait as him, elemental gates count players 3 and 4, the leash holds everyone around the group's middle
  (walkers stop at about half the leash from the middle). The three-player regression routes behave as before.
- Seen, not ours: a non-matching Skylander at an elemental gate gets the game's "you need a ... Skylander" hint also
  when a matching one opens it (the same in a plain two-player run).

## 2026-12-10: shared libraries

- A fourth player (experimental); chase figures start at level 5

## 2026-12-10: shared libraries

- Minis as sidekicks, real chase copies, the game icon, player 3 ring fix, player 3 comes with the level, Gotta buy them all

## 2026-12-11: shared libraries

- Ended threads released (long sessions keep less), failed allocations logged

## 2026-12-11: shared libraries

- Linux builds start again (an ended thread joined once)

## 2026-12-12: shared libraries

- per-thread wait counters in the log (Steam Deck report)

## 2026-12-12: shared libraries

- Native Vulkan (experimental) under Graphics interface

## 2026-12-13: shared libraries

- Native Vulkan faster readbacks; setups take /LANGUAGE=auto

## 2026-12-13: shared libraries

- Automatic render path (older Intel graphics draw right)

## 2026-12-14: shared libraries

- One copy of a game at a time (no second copy on the same saves)

## 2026-12-14: shared libraries

- Groundwork in the shared code for a later feature (nothing changes yet)

## 2026-12-15: shared libraries

- Player 3 plays with the third controller and player 4 with the fourth, and their stats pages show their own Skylander; players 3 and 4 no longer appear inside another player (CoL #183)

## 2026-12-16: shared libraries

- Portal menu: a trap's list shows the villains you have caught first; the card stands for the trap put on last

## 2026-12-17: shared libraries

- Much faster on Intel graphics before Arc (Direct3D 12); the Vulkan presenter keeps its pipeline between frames; the Native renderer uses its images again; hiding games in the portal menu with a trap or item on the portal no longer crashes

## 2026-12-17: shared libraries

- The portal menu shows this game's own figure pictures again when several games are installed; the log says when the graphics driver was lost with every renderer

## 2026-12-18: shared libraries

- Settings tidied up: the everyday rows first, a new run asks first; Trap Team shows a trap's villain bigger; Imaginators shows 18 more variants with their own picture

## 2026-12-21: shared libraries

- After a skipped movie the next one plays in full; the log says when a save is made or could not be made

## 2026-12-22: shared libraries

- Online co-op: a friend's own figures show their own level and gold, and up to 1024 of them are listed

## 2026-12-22: shared libraries

- New look for the portal menu and the F4 menus; a swap wheel; left and right click attack; a magic item can be chosen when the game asks for a Skylander

## 2026-12-23: shared libraries

- Faster on Intel graphics, and a faster preset for laptops; the normal version of a Skylander on its card; marks for special toys; player 2 can leave the game again; better problem reports

## 2026-12-23: shared libraries

- The Nuzlocke run; Dragon's Peak's third star; dots for a Skylander's versions

## 2026-12-24: shared libraries

- The game as a still picture behind the portal menu, a fixed order in it, the settings menu in rows

## 2026-12-25: shared libraries

- No old picture data after a level's memory is used again, Show cheats at once, Performance for new installs at 1x

## 2026-12-27: shared libraries

- Game mode switches with random Soul Gems and Adventure Packs, photo mode in all six games, safer figure saves

## 2026-12-28: rumble above 60 FPS

- The controller rumbles as long at 120 or 240 FPS as at 60 (rumble_time_hook.cpp). The game counted every frame as a 60th of a second.

## 2026-12-29: shared libraries

- Our menus in ten more languages, the rules of a run are chosen before it starts, Spyro shadows without blocks, the balls of Midnight Museum roll as on the console
