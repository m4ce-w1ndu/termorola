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

`scripts/mkbootanim.py` draws the mark (the intro and loop of the boot animation) and renders the
recovery graphics (`device/sony/amami/recovery/res/images/`):

    scripts/mkbootanim.py --recovery-res <dir>

## The character

`termorola_character.png` is the pixel-art character: 32x56 RGBA, transparent. It is never edited or
smoothed: everything scales it by whole numbers with nearest neighbour, and the "Termorola"
wordmark next to it is drawn on the same pixel grid (a 5x7 pixel font in the script, so no font
file is bundled). `generate_assets.py` renders, from it and from `scripts/mkbootanim.py`'s mark:

- `assets/character-8x.png` (256x448, transparent), `assets/icon-512.png` (on black),
  `assets/banner.png` (character and wordmark, for the README);
- `assets/bootanimation-preview.gif`: half-size preview of the boot animation;
- with `--tree`: the boot animation, `device/sony/rhine-common/bootanimation/bootanimation.zip`
  (720x1280, 24 fps: the mark's intro, then the character jumps out of "termorola" and idles
  above a pixel loading indicator), and the setup wizard art in
  `device/sony/rhine-common/overlay-termorola-art/` (welcome and finish screens, light and dark).

```sh
python3 branding/generate_assets.py --tree src/lineage-22.2
```

Lineage's `gen-bootanimation.zip` rule copies `TARGET_BOOTANIMATION` by path without depending on
it, so after changing the zip delete its cached copy before building, or the old one is installed:

```sh
rm -f src/lineage-22.2/out/soong/.intermediates/vendor/lineage/bootanimation/gen-bootanimation.zip/gen/bootanimation.zip
```

The kernel splash before the boot animation stays Sony's logo (`scripts/mklogo.py`).
