# Termorola brand

- `termorola-mark.svg`: the mark (a lowercase t in a rounded square, with a cursor dot).
- `termorola-mark-crown.svg`: **the next mark** (chosen 2026-12-08, not in a build yet). The same t
  and dot, with the square's top edge drawn as a mural crown, inspired by an Italian municipal
  coat of arms. Deliberately single-colour, without the arms' own colours or ribbon. To
  integrate in the next builds: setup wizard logo (`packages/apps/SetupWizard/res/drawable/logo.xml`,
  overlaid from `device/sony/rhine-common/overlay-termorola`), boot animation and recovery graphics
  (`scripts/mkbootanim.py`).
- Colors: black `#000000` background, light `#eef0f3`, teal `#2fc5b4`, light teal `#8de3d9`.
- Name: "termorola" in lowercase, [Sora](https://github.com/sorafont/sora) weight 500
  (`fonts/`, SIL Open Font License, see `fonts/OFL-Sora.txt`).

`scripts/mkbootanim.py` renders the boot animation (`device/sony/rhine-common/bootanimation/`) and
the recovery graphics (`device/sony/amami/recovery/res/images/`) from this geometry:

    scripts/mkbootanim.py --bootanimation <zip> --preview preview.gif --recovery-res <dir>

The kernel splash before the boot animation stays Sony's logo (`scripts/mklogo.py`).
