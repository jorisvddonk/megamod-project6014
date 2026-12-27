# Conversation Packs (convpack) in Project 6014

Conversation Packs are Markdown-style conversations compiled to QuestVM/Tzo
bytecode and played by the game's real communication screen. This fork runs
them through the same comm pipeline as built-in conversations (`HailAlien` /
`DoCommunication`), with subtitles, the comm frame and the normal response UI.

## Requirements

- **Node.js with `npm` / `npx` on `PATH`** — the debug menu compiles packs with:

  ```sh
  npx questmark-convpack --input <pack.json> --world <world.json> --output <out.tzo.json>
  ```

  `npx` downloads/caches the published `questmark-convpack` package on first
  use, so the first compile needs network access (afterwards the npm cache is
  reused).
- No compiler checkout is needed. If you need to run a specific local compiler
  executable instead, point `P6014_CONVPACK_BIN` at it; the debug menu still
  passes `--input <pack.json> --world <world.json> --output <out.tzo.json>`.

## Where to put packs

Put a pack in any folder you like and tell the game where to scan with
`P6014_CONVPACK_ROOTS` (colon-separated list of directories):

```sh
export P6014_CONVPACK_ROOTS="$HOME/convpacks"
./start-p6014.sh
```

A pack consists of two files:

```text
$HOME/convpacks/my-pack/pack.json
$HOME/convpacks/my-pack/world.json
```

`world.json` is looked for next to `pack.json`, or one directory up if it is
not beside it. The debug menu also lists standalone compiled scripts
(`*.tzo.json` or any JSON containing a `programList`) under the same roots —
for example the legacy samples in `questmark/`.

### Environment variables

| Variable | Purpose | Default |
| --- | --- | --- |
| `P6014_CONVPACK_ROOTS` | Colon-separated directories scanned for `pack.json` and compiled Tzo/VMState JSON scripts. | `.` |
| `P6014_CONVPACK_BIN` | Optional direct path to the `convpack` executable, overriding `npx questmark-convpack`. | use `npx questmark-convpack` |
| `P6014_CONVPACK_CACHE` | Where compiled `.tzo.json` files are written. | `$UQM_CONFIG_DIR/convpack-cache` (fallback `$TMPDIR/p6014-convpack-cache`) |

No user-specific paths are hardcoded; everything comes from these env vars or
the current directory. A compiled pack is cached by a hash of its source path
plus its directory name, and is recompiled every time you choose
**Compile & play convpack...**.

## Using the debug menu

Open the debug-tools overlay with **F12** (or the key bound to **Debug Tools** in
Setup → Controls Setup → Edit Menu Controls). On Mac laptops F12 may be a media
key; use Fn+F12 or bind another key (for example F8/F9) in that menu. The
overlay works over any screen, captures/restores the screen underneath, and has
these tools:

### Convpack

Menu entries:

- **Sandbox mode: ON/OFF** (default **ON**)
- **Quick check (terminal shell): OFF/ON** (default **OFF** → real conversation
  player)
- **Compile & play convpack... (N packs)** — scan roots, pick a pack, compile
  it with `npx questmark-convpack`, then play the result.
- **Play Tzo script... (N scripts)** — play an existing compiled `.tzo.json` /
  VMState JSON without compiling.
- **Reload pack list** — rescan the roots after adding/removing packs.

Playback modes:

- **Real conversation player (default):** runs the script through the real
  comm screen (`HailAlien`/`DoCommunication`) with subtitles, animations,
  comm music and the normal response menu. It refuses to start while another
  conversation is active, and restores battle/location flags afterwards so a
  debug playback cannot trigger a battle or encounter.
- **Quick check (terminal shell):** plays the script in the terminal-styled
  Convpack Debug Shell (transcript + `--- CHOOSE ---` menu) for fast logic
  checks without leaving the overlay.

Sandbox/live:

- **Sandbox ON:** the VM reads live engine state when it asks for a flag or
  engine value, but writes go to a VM-local sandbox overlay (never the engine)
  and engine hooks/actions are skipped (GIVE_RU, events, escorts, segue,
  legacy `propSet`/`sisAdd*`/minerals, etc.). Good for trying a conversation
  without changing your campaign.
- **Sandbox OFF (LIVE):** flag writes and engine hooks act on live engine
  state immediately (with action/engine trace entries).

During a real conversation, `Esc` cancels/skips the current talking segment and
returns to the debug menu when the conversation ends. On the conversation
response menu, `Esc` opens the normal p6014 conversation summary; choose the
script's goodbye option to end normally.

### Action Trace

Scrollable log of recent debug/convpack activity: real conversation start/done,
`_<do>` actions with their parameters, refused effects, engine hooks, sandbox
skips, voice/music decisions and compiler start/ok/failure. Use `Del` to clear.

### Global State

Scrollable view of runtime activity, SIS values (crew/fuel/RU/landers/etc.),
debug shell status and all named engine-state properties. Use it after switching
Sandbox OFF to confirm `$convpack.<pack>.*` memory and live changes landed, or
leave Sandbox ON to confirm engine state stayed unchanged.

## Compiling by hand

The debug menu runs the published compiler directly. You can also do it from a
shell:

```sh
npx questmark-convpack --input path/to/pack.json --world path/to/world.json \
  --output /path/to/out.tzo.json
```

Then add the output's directory to `P6014_CONVPACK_ROOTS` and pick it under
**Play Tzo script...**, or place `pack.json`/`world.json` in a root and use
**Compile & play convpack...**.

## Comm presentation and speaker/race selection (Tzo signals)

Presentation is driven by explicit Tzo signals in the script, not by inferring
things from convpack JSON metadata or speaker names. Put initial setup in the
setup block (the instructions before the `__start` label, e.g. at the start of
the Tzo program; this runs on every meeting, including return visits) and
repeat the same signals later to change presentation at runtime. Settings are
staged and captured **per emitted page**: when `emit` (or `_npcPhrase`)
queues a page, the current shell, font and text layout are attached to that
page and applied when the comm screen displays it. Signals emitted between
pages therefore change each page independently even though the VM runs ahead
of playback. Signals are underscore-prefixed optional host hooks: their
handlers peek at stack arguments without popping them, so the script/compiler
emits the matching `pop`s. Unresolved `_` signals are no-ops in plain Tzo
hosts.

- `"<race>" _setSpeaker` (alias/legacy `_showPortrait`): selects an explicit
  p6014 comm race shell for the following page(s) — portrait/animation, font,
  colour map, and base music (unless pack music owns music). A shell change
  between pages clears the frame area and reinitialises the comm animations
  for the new portrait. Accepted keys are the p6014 race modules
  (`yehat`, `pkunk`, `spathi`, `zoq`/`zoqfotpik`, `syreen`, `vux`, `orz`, ...),
  case-insensitive, with optional `race:`/`alien:` prefix; `pik` is accepted
  as an alias for `pkunk`. No automatic speaker-name guessing: an unknown key
  logs a warning and leaves the current shell (the debug player starts on the
  Starbase shell).
- `<x> <y> <width> "<halign>" "<valign>" _setSpeakerTextLayout`: sets the
  speaker text anchor/width and alignment (`left`/`center`/`right`,
  `top`/`middle`/`bottom`); `x` and `width` are normalized `0..1` over the
  picture width, `y` over the picture height of the page's portrait.
  Call `pop` five times after the signal.
- `"<font-name>" _setFont`: selects the host game's font by resource name,
  e.g. `"comm.yehat.font" _setFont pop`. Fonts are not TTF/OTF/WOFF2
  files: the pack format's `display.font.file` (and per-speaker `font`) carry
  the game font name, and the compiler emits `_setFont` in the setup block and
  per page; each page uses the font in force when it was emitted.
- `"<music-path>" _playMod`: existing music signal (loads a supported audio
  file, e.g. OGG; no MP3 support). Emitted by the compiler at `__start` when
  `display.music` is set.
- In the Quick check terminal shell these signals only add trace entries.

Engine state access: the Tzo `context` is VM-local scratch only (page
metadata, temporaries, action parameters); it is never copied to or from game
state. World flags and persistent pack memory (`$convpack.<pack>.*` except
scratch keys) use the host state foreign functions:

| Function | Stack | Meaning |
| --- | --- | --- |
| `flagGet` | name → value | read live state / saved named state / declared default |
| `flagSet` | value, name → — | write game state or live field immediately |
| `flagHas` | name → 1/0 | whether host state currently has that key |
| `flagDel` | name → — | remove the key from host state |

Special flags (`RU`, `FUEL`, `CREW`, `LANDERS`, `FLEET_ROOM`, `CAPTAIN_NAME`,
`SHIP_NAME`, `WON_LAST_BATTLE`, `IN_LAST_BATTLE`, …) read and write the live
engine fields directly on each call, so they cannot go stale while a
conversation is open. `ERA`, `MAP` and `PLACE` are computed from the live
location on every `flagGet`; a pack effect that sets them (R75) keeps a
conversation-local override in the VM context until the conversation ends. Bytecode compiled before this change (using
`getContext`/`setContext` for flags) must be recompiled with the updated
compiler.

Preflight checks (emitted by the compiler in the setup block from the pack's
`interface`):

- `"<FLAG>" _requireFlag pop`: warns
  `QuestVM: preflight missing flag '<FLAG>'` if the game does not know that
  flag. A pack still plays; unknown flags keep their declared defaults.
- `"<ACTION>" _requireAction pop`: warns
  `QuestVM: preflight missing action '<ACTION>'` if the game has no handler
  for that action. The pack still plays and unknown actions remain no-ops.

Sphere-of-influence changes: `CHANGE_SPHERE` is supported both as a world
action signal (`_CHANGE_SPHERE`, params in the world action's declared order)
and as a direct Tzo stack signal with five arguments bottom → top:
`"<race>" <x> <y> <days> <growth> _CHANGE_SPHERE pop pop pop pop pop`.
`x`/`y` are starmap universe coordinates (the same values as star locations),
`days` is travel time 0..255, and `growth` is signed strength change per day
(-127..127; 0 stops growth). It updates `dest_loc`/`days_left`/`growth` like
`SetRaceDest` and starts sphere tracking; sandbox mode skips it.

Example setup block (before `__start`):

```text
"yehat" _setSpeaker pop
0.5 0.25 0.75 "center" "bottom" _setSpeakerTextLayout pop pop pop pop pop
"comm.yehat.font" _setFont pop
```

Check `QuestVM: debug portrait race 'yehat' for speaker 'yehat'`,
`Comm: content frame=comm.yehat.graphics ...`, `QuestVM: speaker text ...` and
`QuestVM: font '...'` in the debug log and inspect the screenshot.

## Included samples

- `src/uqm/convpack_samples/yehat_contact/` — bundled Conversation Pack
  (`pack.json` + `world.json` + precompiled `yehat_contact.tzo.json`). The compiler emits `_setSpeaker "Yehat"` and `_setFont "comm.yehat.font"`
  in the setup block before `__start` (and per page), selecting the Yehat comm
  graphics set. Point `P6014_CONVPACK_ROOTS` at that folder (or at the
  repository root; the scanner finds `pack.json` up to depth 6) and use
  **Compile & play convpack...** or **Play Tzo script...**.
- `questmark/` contains legacy Questmark sample conversations (plus regenerated
  JSON) that use the host functions registered by UQM's QuestVM host; set
  `P6014_CONVPACK_ROOTS` to that directory and use **Play Tzo script...**.
  `androsynth.UNPORTABLE` is a note explaining why the androsynth conversation
  is not ported.

## End-of-run diff

After a real or Quick check debug run ends, the debug overlay opens **DEBUG RUN
DIFF**: it lists added/changed/removed Tzo context entries (`== TZO CONTEXT ==`)
and global settings changes (`== GLOBAL SETTINGS ==`, runtime/clock/SIS fields
and named engine state, including `$convpack.*`). Use PgUp/PgDn to scroll;
**Enter** closes the overlay and goes to the current game screen/menu, while
Esc/F12 returns to the Convpack menu. The diff is computed from snapshots taken
before the VM runs and just before its cleanup.

## When a script goes wrong / crashes

QuestVM/convpack errors are handled inside the game where possible:

- **Load-time problems** (bad JSON, missing file, malformed `programList`,
  unknown non-underscore opcode/function) are rejected before the comm opens.
  The debug overlay shows the reason:
  `Could not start real conversation playback: unknown function '<name>'`.
- **Runtime problems** (`getContext` missing key, stack underflow/overflow,
  operand type errors, unknown or out-of-range `goto`, unmatched `{`, or an
  infinite loop exceeding the 1,000,000-step budget) set a VM error instead of
  killing the process. A real conversation ends cleanly back at the Convpack
  menu; Quick check appends a `VM error: ...` line and shows `ENDED`. The
  error is written to the debug log and Action Trace as
  `QuestVM: VM error: ...`. (Underscore-prefixed host hooks such as `_playMod`
  remain no-ops if the host does not implement them.)

What to do **after** a real game process crash (a hard SIGSEGV/abort outside
the VM guards, e.g. a native engine/audio crash):

1. Check the debug log: `./start-p6014.sh` writes `/tmp/p6014-debug.log`
   (automated runs write `$DIR/debug.log`). The crash handler appends
   `[p6014] CRASH signal=N` followed by a backtrace.
2. Note the script you were playing and reproduce in an isolated run using
   `tools/test-run.sh` (and preferably Sandbox mode ON plus Quick check first).
3. Attach the debug log excerpt and the script/JSON to the bug report.
4. Work around it in the meantime by avoiding the offending script or using
   the terminal Quick check to inspect where it stops.

## Testing

See `TESTING.md` → **Debug tools overlay (F12)** for the checks covering the
debug menu, convpack compile/play, sandbox/live state, Action Trace, Global
State, safe VM failure, and the screen matrix. Automated test runs use
`tools/test-run.sh` so they never touch the user's live session, logs or
screenshots.
