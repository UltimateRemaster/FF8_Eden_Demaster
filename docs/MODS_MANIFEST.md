# The mods manifest

The Demaster loads mods from one list, `mods\mods_manifest.json` in the game's folder. Nothing is extracted and nothing
is copied: a file the list gives is read where the mod has it, and any other comes from `main.zzz` or `other.zzz`, as in
the game without mods. The Demaster does not decide which mod wins: whatever writes the list (a launcher, a mod manager,
a person) already has.

`DIRECT_IO=1` in `demaster.conf` turns it on. There is no other source: a `DEMASTER_EXP` folder is not read.

## Format

UTF-8 JSON, with or without a byte order mark.

```json
{
  "schema": 1,
  "sources": [
    "mods\\Battlefield Pack",
    "mods\\Another Mod\\Variant B"
  ],
  "files": {
    "textures\\battle.fs\\hd_new\\a0stg016_18_10.dds": 0,
    "data\\field.fs": 1
  }
}
```

- `schema`: `1`. Another number is refused.
- `sources`: folders, relative to the game's folder.
- `files`: for each file, its name in the game and the number of its folder in `sources`, counted from 0. The file is in
  that folder under that same name: `data\field.fs` above is `mods\Another Mod\Variant B\data\field.fs`.
- Other members are ignored, so a writer may keep notes of its own.

Names are matched as the game matches them: `A` to `Z` equal to `a` to `z`, `/` equal to `\`. A name given twice counts by
its last one. In JSON a `\` is written `\\`; `/` needs no escape.

Where a mod keeps its files in a folder of its own (`Mod\DEMASTER_EXP\textures\...`), that folder is the source
(`mods\\Mod\\DEMASTER_EXP`), and the names start at `textures`.

## What can be named

- Any file of `main.zzz` and `other.zzz`: it takes the place of the original.
- The files only the Demaster knows: `textures\battle.fs\hd_new\*`, `textures\field_bg\*`, `textures\world\dat\*`,
  `hashOutput\<hash>_HD.dds`, and the others its texture patches look for. For these a `.dds` goes before a `.png` of the
  same name, whichever mod each one is from.

## What is refused

The whole list, when any of it is wrong: text that is not UTF-8 or not JSON, a missing member, a source number that is not
in `sources`, a path with a drive, a root, or an empty, `.` or `..` part. The game then runs with its own files only, and
the log (`LOG=1`) says what was wrong and where. The same without a list.

A file the list gives that is not on disk counts as not given. It is looked for once, the first time it is asked for.

The list is read when the game starts. A change counts from the next start on; write it to another file and rename it over
the old one, so that a game starting meanwhile never reads half of it.

## For addons

`findGameFile` and `listGameFiles` (`EXTENSION_API.md`) answer by the same list, from any thread.
