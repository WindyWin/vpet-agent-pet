# Making a pet

A pet is a folder under `assets/` with its own frames, catalog, preview and art terms. A rebuild picks up
every folder that has a `pet.json`; no C++ or CMake changes are needed. Once two or more pets are
known, Settings → Pet shows a **Character** row with a tile per pet, and the chosen pet appears after
a restart: Settings shows **Restart now** while the choice waits, and asks once more when it closes. VPet ships with the app; additional pets are imported
from `.agentpet` archives in the [gallery](https://github.com/WindyWin/agent-pet-gallery/releases).
`agent-pet --pet <id>` runs an installed pet once without saving the choice.
Only the running pet's artwork is loaded.
To add animations to an existing pet without a rebuild, make a [plugin pack](plugins.md) instead.

The `.agentpet` format is defined in
[ADR 0041 — Packs](adr/0041-packs.md), including metadata, limits, licensing and
compatibility. VPet is the only built-in pet. Local folders and `.agentpet` archives load from disk; online source browsing follows in phase 5. Authoring sources for Fat Cat, Whale Girl, Kuro and Yun live in the gallery repository.

## Importing and removing packs

Choose **Settings → Pet → Import…**, or drop one `.agentpet` file onto the pet or
Settings. Review its name, author, version, licence, source label and full terms,
then choose **Accept terms and install**. Local content is unverified. A replacement
shows the installed version and provenance, including equal versions and downgrades.
Changes are queued until restart so a running pet keeps its frames. After a new pet
installs, Agent Pet asks **Use it now?**: yes selects it and restarts once to show it;
**Later** leaves it for the next start, when it appears under **Pet → Appearance**.
**Pack maintenance → Remove installed pack…** queues removal. Removing the selected pet switches to VPet.

The headless commands show plain English output and require typing `yes`:

```sh
agent-pet import cat.agentpet
agent-pet remove pet local-cat
agent-pet remove plugin example
```

When no pet is running, the CLI commits immediately. Otherwise it queues the change
for restart. A failed validation or replacement retains the previous pack. Pending
changes are serialized per identity; restart before changing the same pack again.

Archives must be ZIP32, stored or deflated, with `pack.json` at their root. The importer
rejects traversal, absolute paths, links, special files, duplicate or case-colliding
paths, encryption, ZIP64, and file types other than JSON, PNG and UTF-8 `.txt`/`.md`.
It checks actual decoded bytes and CRCs, caps expansion at 200:1 per entry, checks PNG
dimensions before decoding, and applies the [ADR limits](adr/0041-packs.md#validation-and-limits).

To author a local pet and package it without rebuilding artwork resources:

```sh
python3 scripts/new_pet.py my-cat --local --name "My Cat" --author "Artist" \
  --terms CAT-TERMS.txt --licenses ./licenses --idle ./frames --license CC0-1.0
python3 scripts/pack.py ~/.local/share/agent-pet/packs/pets/my-cat \
  -o my-cat.agentpet --app /path/to/agent-pet
```

`pack.py` uses the app's `validate-pack <folder>` command, then emits a deterministic
stored ZIP with sorted paths, fixed timestamps and fixed permissions. Install or build
Agent Pet first, or pass `--app`. The output must be outside the source folder. Update
`pack.json.version` and `minAppVersion` when changing the pack or its requirements.

## Installing a local pet

In Settings → Pet, choose **Open pets folder** and copy a complete unpacked pet
folder into it, then restart Agent Pet to refresh the installed-pet list. Settings and About
reuse bounded identity metadata read at startup, without scanning inactive artwork. The display
list includes up to 256 local folders; remove unused folders if that limit is reached. Starting a pet
always validates its complete current contents.
The folder name must match its `id`:

| Platform | Folder |
| --- | --- |
| Linux | `~/.local/share/agent-pet/packs/pets/<id>/` (or under `$XDG_DATA_HOME`) |
| macOS | `~/Library/Application Support/agent-pet/packs/pets/<id>/` |
| Windows | `%APPDATA%\agent-pet\packs\pets\<id>\` |

A local folder contains `pack.json`, `pet.json`, `animations.json`, `manifest.json`,
`preview.png`, frame subfolders and `licenses/<terms>.txt` or `.md`. See
[ADR 0041](adr/0041-packs.md#archive-and-metadata) for the manifest fields.
`pack.json` has `kind: "pet"`, catalog `schema: 2`, a SemVer `version`, and a
`minAppVersion` no newer than the running app. Its id, name and author must agree
with `pet.json`; its `terms` path must be `licenses/` plus `pet.json.terms`.
Use the checked-in [`local-cat` fixture](../tests/fixtures/local-pets/local-cat/pack.json)
as a complete minimal example.

Keep catalog and manifest frame paths as `assets/<id>/<folder>/<frame>.png`.
The loader maps that logical prefix to the installed folder. The manifest lists
every referenced frame's byte size and SHA-256. It rejects missing or changed
frames, escaping paths, links, executable files, incompatible metadata and
broken state cues. Limits include 10,000 frame references, 4 MiB per PNG, 2,048
pixels per side, 512 MiB of PNGs and an 8 MiB catalog; previews stay within
512 × 512 pixels. Full limits are in the ADR.

Restart Agent Pet after copying a folder, then open Settings. Character tiles mark these pets **Local**;
the tooltip shows author, licence and any display-metadata failure. Pets with invalid
metadata remain listed but cannot be selected. Choose a pet and restart to play it, or run
`agent-pet --pet <id>` once; activation fully validates its artwork before loading it.
About includes a pet selector to read the artwork terms of installed pets with valid
metadata. Copying a folder does not verify its author or grant permission to redistribute its art.

VPet's id is reserved. During the transition, ids already in the app's resource
index also take priority: a conflicting local folder is listed as unusable.
If a saved pet is removed or becomes invalid, VPet runs instead, the log and
Settings explain why, and the saved choice is retained. Installed folders survive
app updates and are never removed by cleanup of the legacy `pets/*.rcc` download
cache. Edit or replace a local pet only while Agent Pet is stopped.

## A minimal pet

1. Put the art's terms in `licenses/`, for example `licenses/CAT-ARTWORK-TERMS.md`. Packaging, the
   installers and the About dialog carry every file there. Art whose terms do not allow redistribution
   cannot be added.
2. Prepare one idle sequence: a folder of PNG frames, each named with its index and its duration in
   milliseconds, like VPet's: `_000_125.png`, `_001_125.png`, …
3. Scaffold the pet, check it, and run it:

   ```bash
   python3 scripts/new_pet.py cat --name "Cat" --author "Jane Doe" --url https://example.com/cat \
       --terms CAT-ARTWORK-TERMS.md --idle ~/art/cat/idle
   python3 scripts/verify_assets.py
   cmake --build build && ./build/agent-pet --pet cat
   ```

   The catalog has one state per playback shape (`idle`, `busy`, `hello`, `oops`, `bye` and `held`), all
   playing the idle sequence, and maps every cue the app raises onto them, so the pet already works.
4. Add sequences and give states their own art:

   ```bash
   python3 scripts/add_sequences.py --pet cat --source ~/art/cat think/start think/loop think/end
   ```

   Then edit `assets/cat/animations.json`. Add a state for the new sequences, for example
   `"think": ["think/start", "think/loop", "think/end"]` with `"playback": {"think": {"mode": "phased",
   "after": "idle"}}`, and point the cue at it: `"cues": {"thinking": "think", …}`. Set each sequence's
   `state` field to a state that uses it. Run `python3 scripts/verify_assets.py` until it says OK, then
   `ctest --test-dir build -R pets`, which checks every bundled pet against the cues below.

## The folder

```text
assets/<id>/
  pet.json          identity and credits
  animations.json   the catalog, in the same format as VPet's
  preview.png       the Settings tile, at most 512 × 512 pixels
  manifest.json     every frame file with its size and SHA-256
  <folders>/…       PNG frame sequences, one folder each
licenses/<terms>    the art's terms
```

| `pet.json` key | Value |
| --- | --- |
| `schema_version` | `1` |
| `id` | the folder name: lowercase letters, digits and `-`, at most 32 |
| `name` | shown on the tile as written, 1–64 characters |
| `author` | the artwork credit in About, 1–128 characters |
| `url` | optional `https://` page that About links with the credit, at most 256 characters |
| `terms` | file name of the art's terms in `licenses/` |
| `preview` | PNG file name at the folder's root |

Unknown keys are errors. Frames live only in subfolders; the folder's root holds only the files above
(VPet also keeps its `available-animations.json` there). Folder names use `A–Z`, `a–z`, `0–9`, `.`, `_`
and `-`, and do not start with `.`. Frame file names are PNGs without any of `" & ' < > ; \ [ ] : * ? |` or control characters, which
the build and Windows cannot carry. No id, folder or file may use a name Windows reserves (`CON`, `PRN`,
`AUX`, `NUL`, `COM0`–`COM9` or `LPT0`–`LPT9`, also with an extension, as in `nul.png`) or end in `.`.
`new_pet.py` and `add_sequences.py` refuse such names before copying anything, and `verify_assets.py`
rejects them. The catalog's `asset_root` (default `assets/<id>`) must lie inside the pet's folder, and every
frame lies under it; `add_sequences.py` refuses to copy frames for a catalog whose `asset_root` does not.

Each frame folder builds into one resource pack, named after the SHA-256 of its resource path
(`artwork-<sha256 of assets/<id>/<folder>>.rcc`). Editing one sequence therefore replaces only its
pack in updates.

## Cues

The app never asks for a state by name. It raises **cues**, and each pet decides what plays. The
vocabulary lives in [`src/animation/cues.json`](../src/animation/cues.json); the C++ catalog,
`new_pet.py` and `verify_assets.py` read it, and nothing else repeats it.

A **state cue** plays one state, which must have the cue's playback. Without an entry in the catalog's
`cues` section it plays its default state, so a pet with VPet's state names needs no mapping. A pet
whose state cues cannot all play does not start; Agent Pet logs why and shows VPet instead.

| Cue | When | Default state | Mode, then |
| --- | --- | --- | --- |
| `idle` | nothing is happening (cannot be remapped) | `idle` | loop, then idle |
| `waiting` | an agent waits on background work | `idle` | loop, then idle |
| `thinking` | an agent is thinking with no tool running | same name | phased, then idle |
| `executing`, `editing`, `delegating`, `browsing`, `searching`, `working`, `reading` | the class of tool an agent is running | same name | phased, then idle |
| `attention` | a session needs you | `needs_input` | phased, then idle |
| `attention-seen` | you have seen a session's request but not answered it yet, and nothing else is going on | `idle` | loop, then idle |
| `exhausted` | the agent's usage limit is reached | `out_of_quota` | loop, then idle |
| `error` | a tool failed | `tool_error` | once, then back to what was playing |
| `turn-finished` | a turn finished, when no `celebrate` pool exists | `turn_finished` | once, then idle |
| `turn-start` | a prompt opens a new turn: one getting-ready beat before the work settles in | `turn_start` | once, then idle |
| `inactive` | every session went quiet | `sleeping` | phased, then idle |
| `nap` | a long quiet spell while idle | `sleeping` | phased, then idle |
| `start` | Agent Pet starts | `starting` | once, then idle |
| `quit` | you quit | `closing` | once, then stop |
| `annoyed`, `quit-angry` | pestered into leaving: the complaint, then the angry exit | `angry`, `closing_angry` | once, then stop |
| `drag` | you drag the pet (needs a state no other cue plays) | `dragging` | phased, then idle |

A phased state has three sequences (start, loop, end) and no `loops` count: it ends when the app moves
on. Art without separate start and end can list the same sequence three times. Cues may share a state.

An authored entrance can opt into `"finish_start": true` in its phased playback policy. Normal changes
then finish the current entrance before playing its end, keeping only the latest request. Returning
to the current state during that entrance cancels the queued exit. Urgent changes and handling still
interrupt immediately. A released held state also finishes its entrance when opted in; keep these
entrances short so a drop stays responsive. After handling, the player reuses the interrupted phased
state's chosen variant when its requested state, mood and bedtime art still match.

For short cyclic actions, `"finish_loop": true` similarly finishes the current loop pass before a
normal exit. This lets an authored recovery begin on the clip's exact last pose, including after a
throw lands. A withdrawn request cancels the queued exit; urgent changes still cut. Use it only for
short loops, since the remaining loop duration becomes part of the response time. The frames and
their timings are unchanged; the player does not restart the loop to finish it.

The tool classes and the turn beats are a vocabulary the app may grow. A cue may name a `fallback`: when
the pet has no state for it, it plays that cue's state instead (the tool cues fall back to `working`, and
`turn-start` to `start`), so a pet that ignores a cue still starts. Map it to your own art with the `cues`
section, or leave it out to inherit the fallback. VPet draws all seven tool classes and the beat.

A **reaction cue** draws one state from a weighted pool, and plays nothing when the pet maps none. Each
state in a pool must end by itself and return to idle (`once`, or `phased` with `loops`). The app never
draws from a pool directly: each of [the pet's own triggers](plugins.md#the-pets-own-triggers) has a
built-in rule that draws from the pool of its cue, and a plugin pack's rules can join it.

A cue is a request, not a promise: the behavior runtime ([0031](adr/0031-behavior-runtime.md)) decides
when it may play, so a surprise waits out an urgent session and a reminder waits until the user is free.
A pet only says how each cue looks.

| Cue | When |
| --- | --- |
| `celebrate` | a turn finished (falls back to the `turn-finished` state cue) |
| `snack`, `milestone` | a treat after a long productive stretch, every hundredth turn |
| `long-turn`, `friday-evening`, `birthday` | how some finished turns are celebrated instead |
| `may20`, `birthday`, `late-night` | special days and hours, among the idle fidgets |
| `todo-done` | a task was ticked in the todo list; falls back to `celebrate` when unmapped |
| `todo-clear` | the last open task of every todo list was ticked; falls back to `milestone`, then `celebrate` |
| `todo-due` | a task in the todo list is due; falls back to `water`, then `eye-break` |
| `todo-undone` | a finished task was opened again; falls back to the state of the `error` cue |
| `todo-heavy` | adding a task made the todo lists long (15, then 30 open); nothing when unmapped |
| `monday`, `lunch`, `leave-work`, `sleep` | the configured clock reminders; `lunch` falls back to `snack`, then `celebrate` when unmapped |
| `eye-break`, `water`, `movement-break`, `reminder-done` | wellness reminders, and answering one |
| `danger`, `konami` | a destructive command starts; the Konami code |
| `subagent-start` | an agent started a subagent: one spawn clip over the work that goes on. Draw it from the work pose and back to it; nothing marks the subagent's end |
| `plugin-event` | a plugin pack's [rule](plugins.md#eventsjson) reacted to an event. The rule names its own state, so a catalog never maps this cue |

The `cues` section maps both kinds:

```json
"cues": {
  "attention": "wave",
  "celebrate": [{"state": "cheer", "weight": 2}, {"state": "spin", "weight": 1}]
}
```

Everything else in the catalog is optional: variants, mood art, bedtime art, ambient fidgets, touch, moves and
activity decoration. VPet's catalog and ADRs 0011–0021 show what each does; [ADR 0029](adr/0029-cues.md)
records the cue design.

`ambient.routine` optionally replaces random idle variations and fidgets with an
ordered cycle. It alternates idle and fidget steps, starting with idle; every step
contains `state`, `sequences` naming an existing normal choice, and `repeat` (1–100).
Idle repeats its whole sequence; phased fidgets repeat their middle phase; one-shots
must use 1. For example, idle ×6 followed by a glance:

```json
"routine": [
  {"state": "idle", "sequences": ["Default/Nomal/1"], "repeat": 6},
  {"state": "fidget_aside", "sequences": ["IDEL/aside/Nomal/A", "IDEL/aside/Nomal/B", "IDEL/aside/Nomal/C"], "repeat": 1}
]
```

Both Subtle and Lively follow this cycle; Off disables it. Activity restarts the
cycle. Mood/bedtime art and the ambient sleep threshold still apply. Omit `routine`
to retain random timing, weighted fidgets, rarity, idle-time tiers and wandering.

An activity's optional `continuity` object describes poses that share a desk:
`sources` lists seated sequences; `landings` maps entrances and performances to
the seated loop they finish in. The player waits for those clips before swapping
props and keeps the latest queued request. `overrides` maps a source sequence to
its destination-state/swap-sequence map (for example, a pen spin that already
removed a monitor). `exit` supplies the departure from a seated pose when the
state's ordinary exit is standing. References must name bundled sequences;
landing loops and override sources must be in `sources`. Without this object,
existing `handover`, `linger` and sustained resumes keep their legacy behavior.
See [VPet's coverage and frame audit](vpet-desk-continuity.md).

`bedtime` maps states to weighted choices using the same `sequences`/`weight` format
as mood art. Each choice must retain that state's phase count. From the configured
bedtime until 06:00, it takes precedence over mood without changing the pet's mood;
states without a mapping keep their ordinary art. See [ADR 0055](adr/0055-bedtime-animations.md).

Each `touch.regions` entry may set `"tap": false` to require a held press for its
reaction (VPet uses this for cheek pinching). The default is `true`. The first
matching region wins for both gestures; tapping a region with `tap: false` opens
sessions without falling through to an overlapping region.

The catalog's `schema_version` is 2. `python3 scripts/migrate_catalog.py <animations.json>…` brings a
schema 1 catalog up to date: it moves its `reactions` into `cues` under the new names.

## Licensing

Each pet carries its own terms; About shows the running pet's credit, link and terms. VPet's artwork
stays under the VPet artwork terms. Keep `THIRD_PARTY_NOTICES.md` in step when a pet's art comes from
elsewhere.

## Build output and the hash tree

For each pet the build writes `pets/<id>/packs.json` into the build folder and stores it in the index
(`artwork.rcc`) as `assets/<id>/packs.json`, beside the pet's `pet.json`, `animations.json` and preview:

```json
{
  "root": "sha256:…",
  "catalog": "sha256:…",
  "packs": [
    {"name": "artwork-…", "sequence": "idle", "sha256": "…", "bytes": 1234}
  ]
}
```

`root` and `catalog` carry a `sha256:` prefix. Each pack's `sha256` is bare hex, and so are the digests
the two inputs below contain. `sequence` is the pack's frame folder relative to the pet's folder, for
example `vup/Default/Nomal/1` for VPet.

- `catalog` is the SHA-256 of `"pet.json <sha256>\nanimations.json <sha256>\n<preview> <sha256>\n"`, where
  `<preview>` is the preview's file name and each digest is that file's SHA-256.
- Each pack lists the built `.rcc` file's SHA-256 and size; packs are sorted by name.
- `root` is the SHA-256 of `"agent-pet-pet-tree 1\ncatalog <catalog>\n"` followed by one
  `"<name> <sha256>\n"` line per pack, in the same order.

VPet resource packs are installed beside the index and found by name. Local pets use validated PNG files. `ctest -R pets`
recomputes every digest from the built files.

## Gallery and migration

The app builds and releases only VPet. Additional pets live in the
[gallery repository](https://github.com/WindyWin/agent-pet-gallery), which builds
standalone `.agentpet` archives with their artwork terms and an official source
index. The old bundled-pet CMake option, downloader and `pets` release publisher
have been removed. VPet's paths and resource pack names remain unchanged.

After upgrading, a saved Fat Cat, Whale Girl, Kuro, Yun or Bocchi selection without
a valid local replacement switches to VPet once and shows a notice linking to
the gallery. A valid imported pack with the same id keeps the selection. Unknown
custom ids retain their existing fallback behavior. `--pet`, `--no-persist` and
smoke tests do not migrate the saved selection.

Normal startup removes only old `<data>/pets/<sha256>.rcc` downloads, their partial
files and `<id>.root` stamps. It leaves unknown files, symlinks, directories,
`<data>/packs/pets` and plugin folders alone. The old GitHub `pets` release is
left available to older app versions; new versions no longer publish to it.

## Convert a VPet workshop mod

In **Settings → Pet → Pack maintenance → Import VPet mod…**, choose a mod folder,
ZIP, or `pet/<name>.lps`. The installed Steam workshop list finds local items
for VPet-Simulator (app **1920960**) across Steam libraries. Discovery is
read-only: it does not subscribe, download, or load workshop code. A workshop
item can contain several pets or only code; select one pet definition when
needed. On Linux/macOS, a copied mod folder works without Steam.

Provide a unique lowercase pet id and the original artwork licence text.
Author and licence labels can come from the mod metadata. **Convert and
review…** shows the conversion report, credit, licence and any replacement
warning; installation requires **Accept terms and install**. Restart to apply
it. Conversion runs in the background; closing its window discards the result.
Bring your own mods and licences: conversion grants no redistribution rights.

The native importer requires no Python:

```bash
agent-pet import --vpet-mod /path/to/mod.zip --id my-pet \
  --author 'Original artist' --license 'LicenseRef-Custom' \
  --terms /path/to/artwork-terms.txt --report my-pet-report.json
```

Use `agent-pet-cli.exe` on Windows. The command prints the report and terms and
requires `yes` before installing (or queuing while the app runs). `--report` is
optional and creates a new JSON file; it will not overwrite an existing file.
ZIP input uses the same bounded ZIP32 checks as pack import, supports Unicode
mod names, and extracts only `.lps` and `.png`. DLLs and other files stay out of
the extracted input. Links, traversal paths, conflicting names, more than
20,000 entries, PNGs over 4 MiB, and more than 512 MiB of PNG data are rejected.
The artwork itself is read without modification except a resized preview when
needed. Steam workshop items are found under each library's
`steamapps/workshop/content/1920960/<item>/` using `libraryfolders.vdf`;
Windows registry, Linux native/Flatpak, and macOS Steam roots are supported.

The Python authoring converter remains available to create a redistributable
`.agentpet` archive when the artwork licence permits it. Install Pillow
(`python -m pip install Pillow`) if idle frames exceed the 512-pixel preview
limit. From `starter/`, with the application built:

```bash
python scripts/convert_vpet_mod.py /path/to/mod -o my-pet.agentpet \
  --id my-pet --author 'Original artist' --license 'LicenseRef-Custom' \
  --terms /path/to/artwork-terms.txt --report my-pet-report.json \
  --app build/agent-pet
```

On Windows use `--app build/agent-pet-cli.exe`. Author and licence labels may
come from `author` / `license` fields in the pet definition; otherwise supply
these options. The terms text is always explicit. If the mod contains several
pets, pass the desired `pet/<name>.lps` instead of the mod directory. `--id`
defaults to `converted-pet`; choose a distinct id for each pet you keep.

The converter uses the app's VPet catalog as its mapping template. Matching
folders supply their own frames; absent mood variants use `Nomal`, then missing
sequences use the mod's `Default` idle. It never copies VPet artwork into the
result. Frame names become portable names without changing ordering or timing.
Only PNG art is copied from graph folders, and the supplied terms are embedded;
DLLs, scripts and other mod content are ignored. Symlinks are rejected.

The JSON report lists exact, normal-mood and idle mappings, cue coverage, unused
PNG folders, tags and raise points. Touch rectangles use VPet's 500-unit coordinate
system. Raise points are recorded only because Agent Pet has no corresponding
catalog field. Movement requires matching art and currently uses the template's
speeds and geometry; review these for characters with different proportions.
Custom graph layouts may require hand-written catalog mappings. The generated
pack passes the app's full validator before consent; the Python archive workflow
also validates through `pack.py`. Shared generated fixtures compare native and
Python catalogs, manifests, reports, frame bytes, ordering and durations.
