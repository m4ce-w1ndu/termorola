# Termorola brand

- `termorola-mark.svg`: the mark (a lowercase t in a rounded square, with a cursor dot).
- Colors: black `#000000` background, light `#eef0f3`, teal `#2fc5b4`, light teal `#8de3d9`.
- Name: "termorola" in lowercase, [Sora](https://github.com/sorafont/sora) weight 500
  (`fonts/`, SIL Open Font License, see `fonts/OFL-Sora.txt`).

`scripts/mkbootanim.py` renders the boot animation (`device/sony/rhine-common/bootanimation/`) and
the recovery graphics (`device/sony/amami/recovery/res/images/`) from this geometry:

    scripts/mkbootanim.py --bootanimation <zip> --preview preview.gif --recovery-res <dir>

The kernel splash before the boot animation stays Sony's logo (`scripts/mklogo.py`).
