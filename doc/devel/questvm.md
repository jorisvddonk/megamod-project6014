= QuestVM integration (Tzo / QuestMark) =

This document is the integration plan for running QuestMark/Yarn Spinner
conversations in UQM-MegaMod / Project 6014 via the QuestVM interpreter from
`tzo-c`.

QuestVM conversations embed dialogue text and audio clip names in Tzo bytecode.
They do not use the per-race `.txt` dialogue files or the `ConversationPhrases`
string table for text.


== Runtime conventions (agreed 2026-12-24) ==

These are the defaults for how Tzo talks to the comm screen and game runtime.
The compiled convpack JSON metadata (`convpack.display`, speaker names, etc.)
is tool/compiler output, not the in-game interface.

- **Tzo signals are the interface.** Presentation/comm changes (speaker/race,
  text anchor/width/alignment, font/size/line-height/colour/outline, music,
  page metadata) are explicit Tzo calls, not inferred from JSON metadata or
  names. No magic speaker-name-to-race mapping.
- **Signals are underscore-prefixed optional host hooks.** Canonical form is
  `_setSpeaker`, `_setSpeakerTextLayout`, `_setFont`, `_playMod`, ... An unknown
  `_name` is a no-op in other Tzo hosts (the VM defaults unresolved `_`
  functions to nop), so scripts/packs stay compatible with OG Tzo.
- **Signals and foreign functions differ in stack consumption.** Foreign
  functions (`emit`, `propGet`, `sisAddCrew`, ...) own their arguments: the
  handler pops them and pushes any return value; callers do not pop. Signals
  (`_playMod`, `_showPortrait`, action signals, ...) only peek at arguments
  and must leave the stack untouched; the emitter pushes args, invokes the
  signal, and pops them afterwards (as the compiler already does for
  `_playMod`/`_showPortrait`). That keeps a missing `_` nop stack-neutral in
  another Tzo host. Never `_pop` inside a signal handler.
- **Initial setup goes in the setup block**, i.e. the init code before the
  `__start` label (executed once when the VM starts), and the same signals can
  be called again at runtime to change presentation dynamically. Because the
  VM runs ahead of the comm screen, settings are staged in `uqm-questmark.c`
  and snapshotted onto each page queued by `emit`/`_npcPhrase`
  (`SpliceTrackData` page tag); `comm.c:CheckSubtitles()` applies that page's
  snapshot when the subtitle becomes active (shell swap + colour map +
  `InitCommAnimations` + clear frame area on a shell change, then font/layout).
  Do not use context keys for presentation state (they would pollute
  game state/saves and the context diff); use signals.
- **Music already works this way:** `_playMod` is an existing Tzo signal
  (`playModSignal` loads with `LoadMusicFile`, owns comm music, falls back to
  base music). Do not add MP3 support; packs use a format the engine can load
  (e.g. OGG).
- **No pack-declared interface/handshake requirement.** The runtime already
  executes actions dynamically and tolerates unknown `_` action signals.
  Capability lists for writers are documented from source/`world.json`; any
  preflight is optional (bytecode scan for unresolved `_` signals, or setup
  `_requireFlag`/`_requireAction` calls if ever wanted) and never refuses a
  pack.
- **Persistence:** pack memory and flags go through the engine's existing
  named state table, not a Tzo context blob. Tzo context is VM-local scratch
  only; world flags and persistent pack memory use `flagGet`, `flagSet`,
  `flagHas`, `flagDel` foreign functions, with special flags mapped to live
  engine fields on every call; `ERA`/`MAP`/`PLACE` are derived live from the
  current location (with conversation-local overrides for R75 writes). Saves add an optional `StKV` named key/value
  chunk (name, type, number/string value) alongside the legacy bitmap chunk;
  old saves load unchanged and old builds skip the new chunk. All current
  named-state properties are written; missing keys fall back to pack/world
  defaults on load. Old bytecode using `getContext`/`setContext` for flags
  must be recompiled.
- **Presentation signals implemented:** `_setSpeaker` (also used for legacy
  `_showPortrait`), `_setSpeakerTextLayout` (normalized `x y width halign valign`, 0..1; y over picture height), `_setFont`
  (font resource name), and existing `_playMod`. All are peek-only signals;
  the emitter pops their arguments. Shell, font and layout take effect per
  emitted page; `_playMod` remains conversation-level.
- **Preflight signals:** compiler emits `_requireFlag` and `_requireAction`
  in the setup block from the pack interface; the game warns when a flag or
  action is not implemented but still plays the pack.
- **Sphere of influence:** `_CHANGE_SPHERE` accepts race, destination x/y,
  days and signed growth (or the equivalent `CHANGE_SPHERE` world action) and
  applies it via `SetRaceDest`-style fleet fields plus `StartSphereTracking`.

== Status ==

Investigation and planning only. No integration code has been committed yet.

An exploratory version exists on `origin/include-tzo-interpreter`, but it is
based on an older copy of the Tzo VM and only exposes a handful of foreign
functions. The plan below targets the current `tzo-c` implementation.


== Goals ==

1. Run QuestMark-compiled (and Yarn Spinner-compiled) conversations in UQM.
2. Support text, audio clip names, choices, game state, SIS/escort/race state,
   segue control, and the comm helpers used by existing conversations.
3. Embed strings and audio clip names in bytecode; no `.txt` dialogue files.
4. Keep SD, 2x, and 4x resolution modes working.
5. Preserve durable game state across save/load.
6. Provide an edit loop: author Markdown/Yarn, compile to JSON, package, run.


== Non-goals for the first integration ==

- Replacing every existing C comm module.
- Full animation scripting. Base `LOCDATA` continues to own ambient/talking
  animations and music.
- Arbitrary persistence of the entire QuestVM context. Durable flags use UQM
  game state properties.


== Components ==

- `tzo-c` (`~/projects/tzo-c`): current C Tzo VM + QuestVM. Builds on macOS.
- QuestMark (`~/projects/questmark`): Markdown-to-Tzo compiler.
- QuestMark-Yarn (`~/projects/questmark-yarn`): Yarn Spinner-to-Tzo compiler.
- UQM comm system:
  - `LOCDATA`, `init_race()`, `RaceCommunication()`, `InitCommunication()`
  - `DoResponsePhrase()`, `NPCPhrase_cb()`, `SpliceTrack()`
  - Lua comm/state bindings in `src/uqm/lua/luafuncs/`


== Architecture ==

The integration follows the exploratory branch's model:

1. Keep an existing race's `LOCDATA` for assets (frame, font, color map, music,
   animations, alt resources).
2. Replace only `init_encounter_func` with a QuestVM driver.
3. QuestMark bytecode drives the encounter through `emit`, `response`, and
   `getResponse`.

The VM runs synchronously on the main thread:

- `init_encounter_func()` creates the VM, loads bytecode, runs until the first
  `getResponse` or completion.
- UQM's `DoInput()` displays choices and waits for input.
- Selecting a response calls the registered response callback, which pushes the
  chosen program counter and resumes the VM.


== Phase plan ==

=== Phase 0: Port Tzo VM (no behavior change) ===

Port current `tzo-c` into `src/uqm/tzo/`.

Files:

    src/uqm/tzo/
        Makeinfo
        tzo.c
        tzo.h
        questvm.c
        questvm.h
        uqm-questmark.c
        uqm-questmark.h
        json_ez.h
        thirdparty/
            Makeinfo
            hashmap.h
            json.h

Makeinfo:

    uqm_SUBDIRS="thirdparty"
    uqm_CFILES="tzo.c questvm.c uqm-questmark.c"
    uqm_HFILES="tzo.h questvm.h json_ez.h uqm-questmark.h"

    thirdparty/Makeinfo:
    uqm_HFILES="hashmap.h json.h"

Hardening before use:

- `getContext` on a missing key must return/log an error, not dereference NULL.
- Foreign function lookup must distinguish registered functions from unknown
  names. Names beginning with `_` may remain no-ops; others should warn and not
  silently do nothing.
- Add `destroyTzoVM()` or a reset path for repeated encounters.

=== Phase 1: Bytecode loading through UQM resources ===

Replace `fopen()`-based loading with UQM content loading, mirroring
`luaUqm_loadScript()`:

    uio_Stream *in = uio_fopen (contentDir, fileName, "rt");

Add a resource type or reuse a `SCRIPT`-style resource that resolves to a
bytecode JSON filename. The loader should:

- resolve the filename from the resource index,
- open it through `contentDir`,
- parse JSON,
- initialize label map and program list,
- fail gracefully with a log message if the file is missing or invalid.

=== Phase 2: Minimal runnable conversation ===

Implement the UQM adapter in `uqm-questmark.c`:

- `emit(clip, text[, timestamp])`
  Maps to `SpliceTrack(clip, text, timestamp, NULL)`.
- `response(pc, label)`
  Maps to `DoResponsePhrase(pc, &ResponseHandler, label)`.
- `getResponse()`
  Pauses the VM and collects choices.
- `ResponseHandler(R)`
  Pushes `R` (which equals the registered `pc`) and resumes.
- `TzoIntro()`
  Runs the VM.
- `uninit` path
  Uninitializes state and frees/reset the VM.

Register minimal foreign functions:

- `getCaptainName`
- `getShipName`
- `addEscortShips`
- `setSegue`
- `getSegue`

Wire one conversation in `init_race()` by wrapping an existing comm, exactly as
the exploratory branch did for `SLYLANDRO_HOME_CONVERSATION`.

=== Phase 3: Audio support ===

QuestMark currently compiles text only. To support audio without `.txt` files,
embed clip names in bytecode.

UQM side:

- Make `emit` variadic or add `npcPhrase(clip, text[, timestamp])`.
- `SpliceTrack(clip, text, timestamp, NULL)` is the target.
- If no clip is provided, use the p6014 fallback clip (`"p6014-voice.ogg"`)
  so subtitles still display.

Compiler/upstream side (not UQM, but part of the full plan):

- QuestMark: allow inline Tzo code such as
  `"clip.ogg" "Hello" npcPhrase`, or extend Markdown with an audio annotation
  that compiles to `pushString clip`, `pushString text`, `invoke npcPhrase`.
- Yarn Spinner: compile line tags such as `#audio:clip.ogg` to the same
  sequence.
- Timestamps can be embedded as a third string when subtitle timing is needed.

=== Phase 4: Full UQM comm/state API coverage ===

Expose UQM functionality as flat QuestVM foreign functions. Names should be
stable and documented. Suggested groups:

Comm:

- `setSegue`, `getSegue`
- `npcNumber(number, format)` (robot voice support)
- `setCustomBaseline(line, x, y, alignment)`
- `getPoint(defaultText, plotName)`
- `getStarName(defaultText, starIndex)`
- `getConstellation(defaultText, starIndex)`
- `getColor(defaultText, starIndex)`
- `swapIfSeeded(...)`, `removeIfSeeded(...)`
- `isInOuttakes`

State:

- `clockGetDate()` -> number or string
- `escortAddShips(shipId, count)`
- `escortCanAddShips(shipId)`
- `escortRemoveShips(shipId[, count])`
- `escortShipCount(shipId)`
- `escortTotalValue()`
- `raceIsAlive(raceId)`
- `raceIsAllied(raceId)`
- `raceIsKnown(raceId)`
- `raceSetAlive(raceId, flag)`
- `raceSetAllied(raceId, flag)`
- `raceSetKnown(raceId, flag)`
- `sisAddCrew(delta)`
- `sisAddFuel(delta)`
- `sisAddLanders(delta)`
- `sisAddResUnits(delta)`
- `sisGetCaptainName()`
- `sisGetCrew()`
- `sisGetFuel()`
- `sisGetLanders()`
- `sisGetResUnits()`
- `sisGetShipName()`
- `propGet(name)`
- `propSet(name, value)`
- `alignText(...)`

Events:

- `eventAddAbsolute(year, month, day, eventId)`
- `eventAddRelative(years, months, days, eventId)`
- `eventRegister(eventId, ...)` (may require callback support; if callbacks are
  not representable, expose a named handler registration instead)
- `eventUnregister(eventId)`

Battle/encounter:

- `instantVictory()` (via `setSegue(Segue_victory)`)
- `startBattle()` (via `setSegue(Segue_hostile)`)
- `isLastBattle()` / outtakes helpers

Implementation strategy:

- Refactor the Lua bindings in `src/uqm/lua/luafuncs/` into reusable C
  functions that take plain C arguments and return plain C values.
- Add thin wrappers for Lua and for QuestVM.
- This avoids maintaining two copies of UQM game logic.

=== Phase 5: Conversation registration and assets ===

Current UQM requires a `CONVERSATION` enum and an `init_race()` case. For an
edit loop with many conversations, support a scalable registration model.

Option A (simple, matches existing code):

- Add a generic `QUESTMARK_CONVERSATION` enum.
- Add one generic comm module, `src/uqm/comm/questmark/`, that wraps a base
  `LOCDATA` (for example starbase or a new neutral narrator).
- Store the bytecode resource name in a global or in a small table keyed by a
  conversation ID.
- Authors replace the single bytecode file or add new enums/cases.

Option B (more scalable):

- Add a `RESOURCE QuestmarkBytecodeRes` field to `LOCDATA`.
- Allow a comm module to specify both base assets and bytecode resource:
  `retval = init_base_comm(); retval->QuestmarkBytecodeRes = "..."; return
  replaceWithQuestMarkConversation(retval);`
- Generate these small comm modules from a tool, similar to
  `tools/port-p6014-comm.py`.

Base assets and resolution modes:

- QuestVM conversations must not bypass per-mode art selection.
- If a conversation wraps an existing race, it inherits that race's assets and
  mode handling.
- If a generic/base conversation is added, its resources must be chosen per
  mode (SD/2x/4x), consistent with `RES_SCALE`/`RES_CASE`.
- Do not use 1x baked-label frames in HD modes.

=== Phase 6: Persistence, memory, and robustness ===

Persistence:

- Durable flags should call UQM game state functions (`propSet`, race setters,
  SIS setters), which are already saved.
- QuestVM context is encounter-local. Document this limitation.
- If context persistence is required, extend the save system or store context
  in a game state property blob.

Memory:

- Implement VM destruction/reset.
- Define string ownership: bytecode strings are owned by the VM; UQM must copy
  any string it stores beyond the encounter.
- Free response map entries and collected text on uninit.

Robustness:

- Validate bytecode shape before running.
- Handle missing files, invalid JSON, unknown opcodes, and missing foreign
  functions with logged errors rather than crashes.
- Reset global VM and response map between encounters.
- Ensure `uninit_encounter_func` frees resources even on early exit/abort.

=== Phase 7: Testing and rollout ===

Testing matrix:

- Build:
  - `ninja -C build-mm`
  - `ninja -C build-p6014`
- Resolution:
  - SD (`resolutionfactor` 0)
  - 2x
  - 4x
- Conversation behavior:
  - text emits
  - audio clip names reach `SpliceTrack()` (verify logs)
  - options display
  - effects run
  - links work
  - `exit` ends conversation
  - `@once` works
  - segue values work (peace/hostile/victory/defeat)
  - game state changes persist after save/load
- Failure modes:
  - missing bytecode file
  - invalid JSON
  - unknown foreign function
  - missing context key

Rollout:

1. Land VM port and loader with no conversation wired.
2. Wire one low-risk conversation (for example Slylandro Home, as the
   exploratory branch did).
3. Add audio and state APIs.
4. Add generic conversation registration.
5. Convert additional conversations incrementally.


== Open questions ==

- Should QuestVM conversations use a neutral base alien or wrap an existing
  race for assets?
- Should `@once` be encounter-local or durable by default?
- Should timestamps be embedded in bytecode or generated by the host?
- Should event callbacks be supported directly, or should QuestMark call named
  handlers registered by UQM?
- How much of the Lua comm API must be mirrored for parity with converted
  conversations?


== References ==

- `doc/devel/lua` -- Lua comm scripting design.
- `src/uqm/lua/luafuncs/commfuncs.c` -- UQM comm API surface.
- `src/uqm/lua/luafuncs/statefuncs.c` -- UQM state API surface.
- `src/libs/sound/trackplayer.h` -- `SpliceTrack()`.
- `src/uqm/commglue.c` -- `init_race()`, `LOCDATA`.
- `src/uqm/campaign6014/comm.c` -- `RaceCommunication()`.
- `origin/include-tzo-interpreter` -- exploratory integration.
- `~/projects/tzo-c` -- current Tzo/QuestVM implementation.
- `~/projects/questmark` -- QuestMark compiler.
- `~/projects/questmark-yarn` -- Yarn Spinner compiler.