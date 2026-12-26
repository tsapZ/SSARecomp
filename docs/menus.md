# Menus and keys

Everything the port adds on top of the game, reachable with a controller or the keyboard. The
menus come from the `feature/portal-menu` branch of the skylanders-portal fork
(`thirdparty/skylanders-portal/src/portal_rex/`), the same as in SwapForceRecomp and GiantsRecomp;
they share one look and hide all input from the game while they are open. They speak the language
the game runs in.

| What | Controller | Keyboard | Setting |
|---|---|---|---|
| Portal menu: put Skylanders and items on the portal | Guide (Xbox), Back + Start, hold Back | F6 | `portal_menu_open_buttons`, `bind_portal_menu` |
| Portal overview: what is on the portal, taken off one by one (the item too) without lifting the Skylander | Back + Y | F5 | `portal_item_off_buttons`, `bind_portal_item_off` |
| Quick swap: the Skylander played before goes back on the portal | Back + X | F2 | `portal_quick_swap_buttons` |
| Swap wheel: hold the button, point at one of the last or pinned Skylanders with the right stick, let go | none set, F4 > Controls | | `portal_swap_wheel_buttons`, `portal_swap_wheel_place` |
| Player menu: which controller is which player | L3 + R3, or F4 > Portal > "Open the player menu" | F9 | `player_menu_buttons`, `bind_player_menu` |
| Photo mode: the game stands still, the camera flies freely, pictures go to Pictures\Skylanders\Spyro's Adventure | F4 > Camera > "Photo mode" | F1 | `bind_photo_mode`, `photo_mode_range`, `photo_mode_walls` |
| Settings menu | Back + RB | F4 | `settings_menu_buttons`, `bind_settings_menu` |
| Achievements | F4 > Game > Achievements | F7 | `bind_achievements` |
| Quit or restart the game (both ask first, "No" chosen) | F4 > Game > "Quit the game" / "Restart the game" | Alt+F4 | |
| All settings (developer list of the SDK) | from the settings menu, last page | F11 | `bind_settings` |
| Debug overlay (FPS) | | F3 | `bind_debug_overlay` |

Button entries are comma-separated: a button (`guide`, `back`, `start`, `a`, `b`, `x`, `y`, `lb`,
`rb`, `ls`, `rs`, `up`, `down`, `left`, `right`), a chord joined with `+`, or `hold_<button>`.

## Portal menu

The chosen Skylander stands in a stone portal, the others in a column per element. LT/RT picks the game, LB/RB what
of it: Skylanders, magic items, crystals, vehicles, traps (what the game has). X shows the details. "Classic menus" on F4 > Portal
(`portal_menu_classic`) keeps the earlier look with framed cards, for the F4 menus too. *Menu animations*
(`portal_menu_animations`) off keeps the portal's light still. R3 pins a Skylander under
Recent; the pinned ones keep their place on the swap wheel. `portal_swap_row` can also show three of them small above the
health bar (`swap`: a few seconds after a swap, `always`); it is off and has no entry on F4.

Opens by itself when the game asks a player for a Skylander (see [portal.md](portal.md)), or with
the buttons above. It lists this game's figures by element with the game's own portraits; X opens a
figure's details (level, gold, hat with its picture and bonuses). Magic items and adventure packs
carry the game's names. The full description of the menu is in SwapForceRecomp's
[menus.md](https://github.com/tsapZ/SwapForceRecomp/blob/main/docs/menus.md).

## Portal check

Opens by itself on the game's "too many Skylanders" and "too many toys / magic items" screens: it lists the figures on the emulated portal, A marks one to take off, Continue
takes them off. See [portal.md](portal.md#portal-check).

## Settings menu

`portal_rex/settings_menu.cpp` draws the menu; `src/settings_pages.cpp` describes its pages:

- **Graphics:** preset (As on the console: 1x without sharpening, 30 FPS, #72; Performance: scale 1 + FSR, base resolution Original; Quality: scale 2 + Automatic sharpening + base resolution Full; Best: scale 3, the same),
  resolution (`resolution_scale`), the base resolution (`scene_size`, Full), sharpening (`present_effect`, Automatic: CAS, FSR 1 when enlarging), distance sharpness (`anisotropic_override`), extra smooth edges (`swap_post_effect`), fullscreen, the screen it opens on (`monitor`), window size.
- **Frame rate:** `frame_rate_limit` (0 = 30 FPS like the console; higher values let the game run
  as fast as the PC allows, its speed stays the same), VSync, graphics accuracy, graphics card, DirectX or Vulkan (`gpu_backend`).
- **Game:** language (automatic, English, German, French, Spanish, Italian), skip logos,
  skip intro movie.
- **Portal:** virtual / both / USB / none (`portal_mode`), open menu automatically, show only my figures, *Shared progress* (`portal_shared_progress`, off: all versions of a Skylander have the same level, gold and upgrades; while it is on, don't swap or sync the figure files by hand, restoring a backup in the menu or in Core of Light is safe).
- **Controls:** the menu buttons, each with a few choices, keyboard and mouse, which player the
  keyboard is.
- **Keyboard, Controller:** the keyboard's key for each controller button; what each controller
  button does in the game (`pad_map_a` ... `pad_map_rs`, e.g. a shoulder button doing B's job) and
  how strongly each player's controller vibrates (`pad_rumble_p1` / `_p2`, 10 % steps, the
  controller buzzes at each change; SwapForceRecomp #71, #73).
- **Advanced:** opens the SDK's list of every setting (F11).

LB / RB switch the page, up / down pick a setting, left / right change it, **Y saves** into
`ssarecomp.toml` (only the changed lines), B closes. For test runs `--config_file=<path>` makes the
app use another settings file.
