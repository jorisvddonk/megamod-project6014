# Yehat contact sample convpack

A small Conversation Pack (format 1.0) whose `display.speakers[0].name` is
`"Yehat"`. The debug player maps that speaker name to the p6014 Yehat comm
graphics set (`p6014_init_yehat_comm`), so playing this pack from the debug
tools menu uses the Yehat portrait, font, colour map, animations and music
instead of the default Starbase shell.

Files:

- `pack.json` / `world.json` — editable source pack and world definition.
- `yehat_contact.tzo.json` — precompiled QuestVM output for **Play Tzo script…**
  (can be regenerated with `npx questmark-convpack --input pack.json --world
  world.json --output yehat_contact.tzo.json`, or use
  **Compile & play convpack…**).

Try it with the debug overlay (F12 → Convpack) and either point
`P6014_CONVPACK_ROOTS` at this directory or at the repository root (the debug
scanner searches `pack.json` directories up to depth 6).

Speaker-to-graphics mapping is case-insensitive and accepts an optional
`race:`/`alien:` prefix; unknown speaker names fall back to the Starbase comm
shell. See `CONVPACK_README.md`.
