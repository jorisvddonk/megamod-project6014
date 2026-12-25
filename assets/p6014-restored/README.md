# Restored Project 6014 content

These files were present in the Project 6014 repository history but were
removed from `sc2/content/` by its cleanup commits
(`b7117ffab` removed `androsyn.txt`, `7b379b7b4` removed the Androsynth comm
art/music and the hires4x Androsynth entries). `sc2/content/uqm.rmp` still
references them, so the Androsynth conversation loaded NULL resources and
crashed, and the unused SlaveRace module referenced undefined ids.

Sources:

- `base/comm/androsyn/androsyn.txt` — `3a0b5e520:sc2/content/base/comm/androsyn/androsyn.txt`
- `base/comm/androsyn/androsyn.ogg`, `androsyn.ani`, `androsyn-000.png` — `7b379b7b4^:sc2/content/base/comm/androsyn/`
- `addons/hires4x/comm/androsyn/` — scaled from the 1x p6014 art to the
  standard p6014 4x comm frame size (1074x474), 2x to 498x220
- `base/comm/slaverace/slaverace-000.png` — downscaled from p6014's hires4x
  SlaveRace art for the unused SlaveRace content shell
- `*-extra.rmp` — index additions for the restored ids (base SlaveRace, HD/2x
  Androsynth font + graphics)

The assembler overlays these on top of the p6014 content directory without
modifying the p6014 checkout.
