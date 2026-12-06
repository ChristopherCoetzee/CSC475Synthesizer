# Rebuild the KITTY demo

From the repository root, install the dependencies in a virtual environment if needed:

```sh
python3 -m venv .venv
source .venv/bin/activate
python -m pip install -r kitty-demo-tools/requirements.txt
```

The published clips and plots have already been generated. To regenerate them from the four original 40-second recordings, run:

```sh
python kitty-demo-tools/build_showcase.py \
  --input ~/Downloads/KITTY_human_voice_combined_v2.wav \
  --saw ~/Downloads/KITTY_combined_output_C4._V2wav.wav \
  --square ~/Downloads/KITTY_combined_output_C4._V3wav.wav \
  --sine ~/Downloads/KITTY_combined_output_C4._V4wav.wav
```

Adjust the input paths if the files have different names. The script writes to `docs/kitty-demo/` by default. Each file is split into eight consecutive five-second intervals, without normalization or time stretching. Original bounces are not duplicated in this package.

To preview, open `docs/kitty-demo/index.html`. On GitHub Pages, publish the `demonstrations` branch from `/docs` (provided that this does not replace an existing Pages deployment), and open the site's `/kitty-demo/` subdirectory. The project README can link to this page when published.
