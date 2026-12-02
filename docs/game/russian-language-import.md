# The Russian language on the supported 0.0.0.2 build

The Russian disc is a separate 0.0.0.4 build (kept as the reference in
[#51](https://github.com/tsapZ/SSARecomp/pull/51)), but its language is data, and the data
formats match. The supported 0.0.0.2 executable can run the
Russian text, fonts and voices; no second executable is needed for the language.

The obstacle is the 0.0.0.2 text renderer. It knows ASCII and U+00A1..U+00FF only. The Russian
table is UTF-8, and the Russian fonts carry the 64 Cyrillic letters as extra glyphs. The renderer
draws neither, even when the table is rebuilt in the supported layout. The same strings draw in
the 0.0.0.4 build because its renderer knows the extra glyphs.

`tools/add_russian_language.py` bridges the two:

- It reads the supported 0.0.0.2 data and the Russian 0.0.0.4 data and checks both
  `default.xex` SHA-256 values before writing anything. The supported hash is
  `e195f5130c1e23fb4654baf7c383ef97d02c89aeb7d4389705ae31235646ef7b`; the Russian one is
  `0598a9638d92ec0070f4fb701323c132427dd76af3cd5a0ebc1d61f211b84041`.
- Input paths are looked up case-aware: the exact spelling first, then a single entry that
  differs only in case (`Textures`/`textures`, `Text`/`text`), as a Windows extraction names them.
  A missing or ambiguous entry stops the tool with the folder and the name it looked for. The
  port resolves `text`/`eng`, `global.port.lxb` and `.russian-import` the same way
  (`src/game/path_case.h`), so a `Text/Eng` extraction is found on Linux too.
- `--out` must be outside the supported, Russian and `--apply` folders and must be missing or an
  empty folder. The check runs before the overlay is written, so the tool cannot overwrite the
  supported data's English files before its backup exists.
- For every supported `text/eng/*.lxb` with a Russian counterpart, it keeps the supported
  table's keys and order and substitutes the Russian string. Each Cyrillic letter moves to the
  Latin-1 codepoint with the same cp1251 byte (`U+0410..U+044F` -> `U+00C0..U+00FF`; `Ё`/`ё` ->
  `U+00A8`/`U+00B8`). Dashes, ellipses, `№` and no-break spaces are folded to characters the
  font has; unmapped characters become `?`.
- It copies the 64-glyph Cyrillic block of each Russian `.fnt` into the font's Latin-1 slots
  (entries 225..288), and `Ё`/`ё` into 201/217. The Russian `.apk` glyph pages are copied too, so
  those slots draw the Cyrillic glyphs at the shifted codepoints.
- It copies `audio/rus/voice.bnk`, `ui/rus/uituning.lxb` and `movies/rus/legal.bik` to the
  English paths.
- It writes an unshifted `text/eng/global.port.lxb` for the port's own menus and status lines.
  The guest reads the shifted `global.lxb`; the port reads `global.port.lxb` when it exists.
- `--apply <copy>` copies the overlay into a copy of the supported data as a transaction. It
  refuses a target whose `default.xex` is not the supported hash, checks every destination stays
  inside the copy and is not a symlink (nor reached through one), and reuses an existing folder
  whose name differs only in case, so it never creates a second `Textures` beside `textures`. The
  `text/eng/.russian-import` marker is read and written through the same resolver, so it lands in
  an existing `Text/Eng` rather than a new `text/eng`.
- An overlay can never carry the tool's own bookkeeping: `.russian-import-backup`,
  `.russian-import-backup.tmp` and the marker are left out of its inputs, so applying an overlay
  cannot overwrite the backup it is about to create.
- Before it writes, `--apply` saves every file it will replace under
  `.russian-import-backup/files/`, and records in `manifest.json` which destinations did not
  exist yet, which directories it will create, and the SHA-256 of every file it writes, so both
  replaced and newly added files can be undone. Each file is copied to a sibling temporary and
  renamed into place, so a destination is never left half-written. If any copy fails or the run
  is interrupted, the original files are restored from the backup and the newly added ones
  removed; the backup itself is kept for a later `--restore`. If that rollback also fails, the
  tool prints that the folder is in a mixed state, prints the rollback error, names the backup
  folder and `--restore`, and exits non-zero.
- `--restore <copy>` puts the saved originals back, deletes the files the import added, removes
  the directories the import created when they are empty, removes the marker and the backup, and
  leaves the copy as it was before `--apply` (apart from the 0-byte `.russian-import-lock` file);
  pre-existing folders are never removed. It also
  unlinks leftover `atomic_copy` temporaries named
  `<dest>.russian-import.<random>.tmp` beside each destination before removing the created
  directories, so a half-written temporary cannot keep an import-created folder alive; other
  `.tmp` files are never touched. It first validates the whole manifest (every path, its state,
  each saved file's SHA-256 and the written digests) and refuses a backup reached through a
  symlink, so an invalid or linked manifest changes nothing. An interrupted `--apply` (a backup
  without the marker) is restored automatically the next time `--apply` runs.
- `--restore` does not check `default.xex`: it must undo the import even when the XEX was swapped
  or removed, as long as `.russian-import-backup` is intact. The backup is moved aside atomically
  to `.russian-import-backup.tmp` before it is deleted, so a delete interrupted half-way cannot
  leave a half-deleted backup that `find_backup` would reject; if deleting that `.tmp` folder
  fails (for example, antivirus holding a file), `--restore` warns and still finishes cleanly, and
  a later `--apply` wipes that `.tmp` folder before starting a fresh backup.
- `--restore` refuses to overwrite or delete a file whose current SHA-256 differs from the one
  `--apply` wrote (the player changed it after the import) and prints the changed files;
  `--force` restores over them. A backup from an older revision whose manifest has no
  `written_sha256` cannot be checked that way and restores without `--force`. A backup left half
  deleted by an interrupted `--restore` (no manifest or a missing saved file) produces a safe
  recovery hint instead of silently blocking both commands: while `.russian-import` is still
  present it tells the player to keep the backup aside and replace the whole data folder with a
  fresh copy of the supported 0.0.0.2 data (so `.russian-import`, `global.port.lxb` and added
  files are not left behind); without the marker it asks the user to verify the originals (or
  re-extract the data folder) before removing the backup. It never suggests re-running `--restore`
  for a missing manifest or saved file, because that would hit the same check again.
- The lock file `.russian-import-lock` is created only after `--apply` has checked the target
  folder and its `default.xex`, and after `--restore` has checked the folder and found a backup,
  so a wrong path or a folder without a backup leaves no stray lock. It is never unlinked:
  closing the handle releases the lock, and unlinking a held `flock` file would let a second run
  lock a new inode (on Windows it would also raise `PermissionError` while another run holds it).
- `--force` restores the old import and applies the overlay again. A marker without a backup is
  from an earlier, non-transactional run: `--force` is refused when it would overwrite a file
  that cannot then be restored, and allowed only when it adds files without replacing any.

The guest still runs the supported 0.0.0.2 `default.xex`. No game data is in this repository.

## How to use it

1. Extract the supported 0.0.0.2 disc into a copy of the data.
2. Extract the Russian 0.0.0.4 disc.
3. Build the overlay:

   ```
   python3 tools/add_russian_language.py \
     --supported /path/to/supported-data \
     --russian /path/to/russian-data \
     --out /path/to/overlay
   ```

4. Apply it to a copy of the supported data:

   ```
   python3 tools/add_russian_language.py \
     --supported /path/to/supported-data \
     --russian /path/to/russian-data \
     --out /path/to/overlay \
     --apply /path/to/supported-copy
   ```

   or copy the overlay's files over the copy by hand. The tool prints what it merged and writes a
   `README.txt` with the two source hashes into the overlay.

5. Start the normal build with `--game_data_root=/path/to/supported-copy --language=english`.
   The guest text works on any 0.0.0.2 build. The port's own status lines and menus need the build
   with the `global.port.lxb` fallback (this PR); without it they read the shifted table and
   show Latin-1 mojibake.

6. To undo the import, put the copy back as it was:

   ```
   python3 tools/add_russian_language.py --restore /path/to/supported-copy
   ```

   A copy made with `--apply` keeps its originals in `.russian-import-backup/` until `--restore`
   runs, so an interrupted or failed run is recoverable, including files the import created.

## The port's own text on screen

The port draws its own menus and status lines with ImGui, and those do not all use the game's
bitmap fonts:

- The game fonts (`textures/ltnob`, `bleeker`) know the Latin-1 codepoints only. In an imported
  font the Cyrillic block sits in the Latin-1 slots (U+00C0..U+00FF, Ё/ё at U+00A8/U+00B8), so
  `src/game/game_fonts.cpp` also offers those `GameFontGlyph`s under their Cyrillic codepoints
  (U+0410..U+044F, U+0401/U+0451). The aliases are added only when the import is present (the
  `text/eng/.russian-import` marker or the `global.port.lxb` table), so a stock data folder is
  unchanged.
- The device font the menus fall back to (Segoe UI, or `FindDefaultUiFontPath` elsewhere) is
  loaded in `src/ssarecomp_app.h` with the Basic Latin, Latin-1, Cyrillic and the Russian
  punctuation ranges, so the UTF-8 `global.port.lxb` text has glyphs there too.

The unit tests need no game data:

```
python3 -m unittest discover -s tools -p 'test_*.py'
```

## What it imports

| Path | Source | Note |
|---|---|---|
| `text/eng/global.lxb` | `text/rus/global.lxb` | supported keys and order; shifted |
| `text/eng/*.lxb` (60 more) | `text/rus/*.lxb` | levels and challenges; shifted |
| `text/eng/global.port.lxb` | `text/rus/global.lxb` | unshifted; for the port's own text |
| `textures/{arial,bleeker,lt,ltnob,robotic}.fnt` | Russian `Textures/*.fnt` | Cyrillic block remapped |
| `textures/{...}.apk` | Russian `Textures/*.apk` | the pages those glyphs draw |
| `audio/eng/voice.bnk` | `audio/rus/voice.bnk` | Russian voices |
| `ui/eng/uituning.lxb` | `ui/rus/uituning.lxb` | UI tuning |
| `movies/eng/legal.bik` | `movies/rus/legal.bik` | legal movie |

The supported table has 2,335 keys; the Russian table has 2,342. The 7 Russian-only keys are not
in the supported frontend and are left out. A lookup of one shows the game's `MissingText`
fallback.

## Tested

On 2026-11-21, Linux, clang 23, Intel Iris Xe (Vulkan, 1x), hidden window, muted audio, software
portal, supported 0.0.0.2 `default.xex`:

- The tool's unit tests pass. The run above covered the original 7 (shift, merge, font layout,
  remap, other-font layout). The transactional apply/restore and case-aware lookup added since
  are covered by synthetic fixtures only (47 tests in all; the 4 that verify case-variant folder
  separation skip when the temporary folder is case-insensitive, such as on Windows or macOS:
  apply/restore including absent
  originals, a failed copy restoring the originals and keeping the backup, a failed rollback
  reporting the mixed state and exit code, the marker in an existing differently-cased parent,
  reserved bookkeeping left out of an overlay and refused in a manifest, a linked backup refused,
  a manifest validated before any change, a legacy marker without a backup refused when it would
  overwrite and allowed when it only adds, reusing an existing folder whose name differs in case,
  refusing a symlinked folder, building the overlay from a case-variant disc, `--out` refused
  when equal to a source or apply folder, inside one, non-empty or a file, no lock file left on
  an invalid target or a folder without a backup, the lock file kept after apply/restore with a
  second run refused while it is held, only import-created directories removed, leftover
  `atomic_copy` temporaries cleaned while unrelated `.tmp` files survive, written digests
  recorded, changed files refused on restore without `--force`, an older manifest without
  `written_sha256` restored without `--force`, `--restore` succeeding after `default.xex` was
  swapped or removed, the backup moved aside to `.russian-import-backup.tmp` before deletion with
  a later `--apply` recovering from a half-deleted one, and the incomplete-backup hint warning
  against deleting an active import's backup without suggesting a re-run that cannot succeed).
- The tool generated the overlay from the extracted discs. The tool farm's `level_027.lxb` is
  byte-identical to the earlier manual farm's; the shifted `global.lxb` differs from the manual
  one only in punctuation handling (the tool folds dashes, ellipses, `№` and no-break spaces).
- Title screen (`НАЖАТЬ ... ЧТОБЫ НАЧАТЬ`), the autosave notice and the save notice are Russian.
  The tool farm's menu run: 0 trouble, 50 FPS.
- A new game reaches Level_027 and its intro. The tool farm: 0 trouble, 60 FPS. The earlier
  manual farm's Level_027 run showed the Russian `Skip` prompt; the tool farm's level table is
  byte-identical to it.
- A save from that run loads from Continue into Level_027 with the build with the
  `global.port.lxb` fallback:
  `Game text: 2335 entries from .../text/eng/global.port.lxb`, `Where: Level_027`, and
  `Discord status: - / Расколотый остров`; 0 trouble, 26.7 FPS while the level loads.
- The earlier unmodified 0.0.0.2 run (manual farm) reads the shifted `global.lxb` and logs the
  port's level name as `Ðàñêîëîòûé îñòðîâ`; the fallback fixes the port's own text.

## Limits

- The font remap overwrites the Latin-1 glyph slots with Cyrillic. English strings that use
  accented Latin-1 letters in the imported table can draw the Cyrillic glyph in that slot; the
  game's English text is otherwise ASCII. The port's own text uses the unshifted
  `global.port.lxb`; its menus draw it with the game fonts' Cyrillic aliases and the device
  font's Cyrillic range above. The glyphs were not checked on a screen here: the DDS/UI paths and
  the stock (unimported) data folder are unchanged, but the actual menu render was not run in
  this environment.
- The imported table is a Russian table: the shared keys are Russian in every language. Use a
  separate copy of the data for each language.
- This is not the 0.0.0.4 build. It does not add the 0.0.0.4 code hooks or the native Cyrillic
  renderer; it uses the supported build's hooks and the shift/remap above. The 0.0.0.4 build
  remains the native path for the renderer and the 0.0.0.4 code work.
- The tool writes files only; it does not download or ship game data. The user supplies both
  discs. The `--apply` target should be a copy: the tool overwrites the files it imports.
