#!/usr/bin/env python3
"""The browser version for GitHub Pages: fm1-base's emulator build (tools/build.py dream --web, in dream/build/emu)
copied to docs/play/ in D.R.E.A.M.S's colours, with its fonts.
Usage (from the repository's root): python3 dream/tools/make_play.py [path/to/fm1-base]"""
import re, shutil, sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
EMU = ROOT / "dream" / "build" / "emu"
FM1 = Path(sys.argv[1]) if len(sys.argv) > 1 else Path.home() / "fm1-base"
EMU = EMU if (EMU / "app.wasm").exists() else FM1 / "dream" / "build" / "emu"
OUT = ROOT / "docs" / "play"

CSS = """
/* D.R.E.A.M.S: the night palette (deep blacks, navy, purple; neon pink, magenta, cyan, orange, yellow) */
@font-face { font-family: "Audiowide"; src: url("fonts/Audiowide-Regular.ttf") format("truetype"); font-display: swap; }
:root, :root[data-theme], :root:not([data-theme="light"]) { --ground: #05040D; --ink: #EDE6FF; --muted: #B9A8E6; --rule: #2A0E4A;
        --accent: #FF2E97; --teal: #00F0FF; --card: #0B1033; --bad: #FF8A1F; --focus: #FFE53B; color-scheme: dark; }
body { background: radial-gradient(ellipse at 50% 0%, #2A0E4A 0%, #0B1033 45%, #05040D 80%) fixed; }
h1 { font-family: "Audiowide", "Barlow Semi Condensed", sans-serif; font-weight: 400; letter-spacing: .06em;
     background: linear-gradient(180deg, #FFE53B 0%, #FF8A1F 45%, #FF2E97 75%, #E400FF 100%); -webkit-background-clip: text;
     background-clip: text; color: transparent; filter: drop-shadow(0 0 10px rgba(255,46,151,.55)); }
header p { color: #00F0FF; }
"""
HEADER = """<header>
  <h1>D.R.E.A.M.S</h1>
  <p>Dreamwave, chillwave and synthwave on the M-VAVE FM-1, in your browser. Press Switch on, then REC to roll a song idea.</p>
  <nav><a href="../cheatsheet.html">Cheat sheet</a><a href="https://github.com/saeen007/Dream/blob/main/dream/docs/MANUAL.md">Manual</a><a href="https://github.com/saeen007/Dream">Source</a></nav>
</header>"""

if not (EMU / "app.wasm").exists():
    raise SystemExit(f"no emulator build in {EMU}: run tools/build.py dream --web in fm1-base first")
(OUT / "fonts").mkdir(parents=True, exist_ok=True)
for f in ["app.js", "app.wasm", "app_worklet.js", "worklet.js"]:
    shutil.copy(EMU / f, OUT / f)
shutil.copytree(EMU / "parts", OUT / "parts", dirs_exist_ok=True)
for f in (FM1 / "web" / "fonts").glob("*"):
    shutil.copy(f, OUT / "fonts" / f.name)
for f in ["Audiowide-Regular.ttf", "Audiowide-OFL.txt", "ChakraPetch-Medium.ttf", "ChakraPetch-SemiBold.ttf", "ChakraPetch-OFL.txt"]:
    shutil.copy(ROOT / "dream" / "fonts" / f, OUT / "fonts" / f)
s = (EMU / "index.html").read_text()
s = s.replace("</style>", CSS + "</style>", 1)
s = s.replace('href="../fonts/fonts.css"', 'href="fonts/fonts.css"')   # (the fonts beside the page, not fm1-base's web/fonts)
s = re.sub(r"<title>[^<]*</title>", "<title>D.R.E.A.M.S - play in your browser</title>", s, count=1)
s = re.sub(r"<header>\s*<h1>[^<]*</h1>\s*</header>", HEADER, s, count=1)
(OUT / "index.html").write_text(s)
print(f"docs/play/ from {EMU}")
