# Agent rules for this repo

Project 6014 campaign running on MegaMod. Read these first:

1. `README.md` — what this fork is.
2. `CAMPAIGN.md` — the two-campaign architecture, port phases, known risks.
3. **`TESTING.md` — the test plan. Keep it handy and keep it current.**

## The test plan rule (non-negotiable)

- Every behaviour change adds or updates a check in `TESTING.md`.
- Before saying something works, run the relevant checks from `TESTING.md` and
  keep the evidence (screenshot path, log excerpt, tool output).
- If a check cannot be run, say so explicitly — never imply it was.
- If you find a new failure mode, add it to the regression catalogue
  (`TESTING.md` §6) with its signature, so the next session re-checks it.

## Evidence rule

Do not claim a fix without self-produced evidence. "Should work", "looks right
now" and "the code is correct" are not evidence. Capture the screen with the
control socket (`shot`), read the log, or print the data — then look at it.

## Resolution modes (all of them must work)

The game runs in **SD and in several HD modes**: `resolutionfactor` 0 (SD),
1 (2x) and 2 (4x) - see `RES_SCALE`/`RES_CASE`/`RES_STAT_SCALE` and the config
(`~/.uqm-megamod-p6014/uqm.cfg`). Content ships per-mode art (base/, hires2x/,
hires4x/; MegaMod: classic + `mm-hd`).

- Every UI/art change must be checked in **all** modes it can run in, not just
  the one you happen to have configured. Fixing a layout at 4x must not break
  2x or SD.
- SD art must never be loaded while an HD mode is active (and vice versa):
  p6014's 1x frames frequently carry baked labels or are upscaled chunky -
  they belong in SD only.
- When you add or override art, state which mode(s) it is for and why.

## Porting rules

- **p6014 code leads** for campaign behaviour and content: conversations,
  story triggers, generators, SIS/status/outfit behaviour, menus. If p6014 does
  it, port it; do not substitute a "similar enough" MegaMod behaviour.
- **MegaMod owns engine/UI architecture**: contexts, canvases, fonts, resource
  loading, the renderer. Campaign code calls into it.
- Campaign screens render at MegaMod's HD geometry (4x), not p6014's ~3.1x.
- Art: prefer p6014's **HD** frames. Its 1x frames often have text baked in
  (`CAPTAIN`/`FUEL`/`CREW` in the SIS panel, outfit labels) with black label
  backgrounds — using them produces boxes behind live text.
- The campaign ship is the **Explorer**, never the Vindicator, and the Procyon
  starbase backdrop is the **blue** one (red is a slave shield).
- UI fixes are position-only by default. Do not swap fonts, add blit/scale
  pipelines or restyle panels unless the user asks for it.

## Build & run rules

- Both builds must stay green: `ninja -C build-mm` and `ninja -C build-p6014`.
- Launch the campaign with `./start-p6014.sh` (builds, assembles content, runs).
- Never launch or kill managed services by hand; proxy/cafe run under launchd.

### Never disturb the user's session

The user plays the same build while you work.

- **Never `pkill`/`killall` the game.** Only kill an instance you started, by
  exact PID, after confirming with `ps -E -o pid,command -p <pid>` that it is
  yours.
- A **hung or crashed** process must be killed - a wedged game holds the window
  and burns CPU, and there is nothing to gain by leaving it. Kill that exact
  PID (yours, or a run you were asked to clean up) and record it in the run's
  notes. Never kill a live session the user is playing.
- **Never delete or reuse** `/tmp/shots`, `/tmp/p6014-input.sock` or
  `/tmp/p6014-debug.log`. Every automated run gets its own run id and paths:
  `eval "$(tools/test-run.sh | sed 's/^/export /')"`.
- For automated runs do not use `./start-p6014.sh` (it rebuilds, reassembles
  content and truncates the shared logs). Launch the built binary directly via
  `tools/test-run.sh`.
- Use `P6014_SKIP_INTRO=1` in tests; never sit through the intro.
- **Audio is the opposite for the two audiences:** agent/test runs are always
  silent (`tools/test-run.sh` exports `P6014_NO_AUDIO=1`); the user's own
  `./start-p6014.sh` must always have sound (never set `P6014_NO_AUDIO` there,
  never default it on). If the user reports "no audio", check the launcher
  first.

### Parallelise

Fan work out to subagents instead of serialising it: art/content, engine bugs,
story analysis and harness work are independent. Keep `TASKS.md` current — it is
the shared list of what is in flight, who owns it, and what is waiting on a
verification run. Do not burn foreground time watching the game run; start the
run, do other work, come back to the screenshots.

- Verify by driving the game over the control socket (`TESTING.md` §3). Never
  ask the user to check something you can capture yourself.

## Commits

Explain the cause, the fix and the evidence in the commit message. One logical
change per commit; keep unrelated cleanups out.
