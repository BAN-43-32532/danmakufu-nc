# Windows icons

Install Python 3.10+, Cairo, CairoSVG and Pillow. Run from the repository root.

~~~powershell
python -m pip install cairosvg Pillow
python asset/icon/build_windows_icon_pack.py
python asset/icon/build_config_icon_pack.py
~~~

The first script builds app/dnc.ico and app/dnc.svg. The second builds app/dnc_config.ico and app/dnc_config.svg and reads app/dnc.ico for comparison. Both decode all ten ICO frames and save previews under the ignored asset/icon/workspace directory.
