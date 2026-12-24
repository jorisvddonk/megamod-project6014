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

- **Sandbox ON:** the VM reads current engine state at load, but never writes
  it back and skips engine hooks/actions (GIVE_RU, events, escorts, segue,
  legacy `propSet`/`sisAdd*`/minerals, etc.). Good for trying a conversation
  without changing your campaign.
- **Sandbox OFF (LIVE):** changes sync back into engine state and live engine
  hooks run (with action/engine trace entries).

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

## Included samples

`questmark/` contains sample Questmark conversations (plus regenerated JSON).
Set `P6014_CONVPACK_ROOTS` to that directory (or a copy) and use **Play Tzo
script...** to try them. They use only the host functions registered by UQM's
QuestVM host. `androsynth.UNPORTABLE` is a short note explaining why the
androsynth conversation is not ported.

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
