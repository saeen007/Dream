#!/usr/bin/env bash
# Pull the latest D.R.E.A.M source, copy it into your fm1-base tree and (optionally) build it.
#   ./sync.sh            copy only
#   ./sync.sh build      copy, then build dream.fwsc for the FM-1 (JieLi toolchain + AC79 SDK)
#   ./sync.sh host       copy, then build the host simulator and run the tests
# FM1=~/fm1-base is where the fm1-base tree lives (override: FM1=/path ./sync.sh build)
set -euo pipefail
HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
FM1="${FM1:-$HOME/fm1-base}"
[ -d "$FM1/tools" ] || { echo "no fm1-base at $FM1: git clone --recursive https://github.com/charlesvestal/fm1-base $FM1"; exit 1; }
# both flash chips: fm1-base must know the newer UC25HQ80 (JEDEC B36014), or saves on newer units stay in RAM
grep -q "0xB36014" "$FM1/device/fm1_flash_ok.h" 2>/dev/null || {
  echo "your fm1-base is too old for newer FM-1 units. Update it first:"
  echo "  git -C $FM1 pull && git -C $FM1 submodule update --init --recursive"; exit 1; }
git -C "$HERE" pull --ff-only -q || true
mkdir -p "$FM1/dream"
find "$FM1/dream" -mindepth 1 -maxdepth 1 ! -name build ! -name web -exec rm -rf {} +   # keep your build output
cp -r "$HERE/dream/." "$FM1/dream/"
echo "D.R.E.A.M $(git -C "$HERE" log -1 --format='%h %s')"
export X0X_FONTSET=chakra X0X_FONT_DIRS="$FM1/dream/fonts"   # the screen's fonts: Chakra Petch (dream/fonts)
cd "$FM1"
case "${1:-}" in
  build)
    JIELI_TOOLCHAIN="${JIELI_TOOLCHAIN:-$HOME/.jieli/toolchain}" AC79_SDK="${AC79_SDK:-$HOME/fw-AC79_AIoT_SDK}" python3 tools/build.py dream
    echo "built: $FM1/dream/build/dream.fwsc" ;;
  host)
    python3 tools/build.py dream --host
    mkdir -p dream/build/host/out
    dream/build/host/dream_host dream/tests/intro.txt dream/build/host/out ;;
esac
