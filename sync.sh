#!/usr/bin/env bash
# Keep ~/fm1-base/dream in step with this repository, build the firmware, and push the build back.
#
#   ./sync.sh            pull the latest code and copy it into ~/fm1-base/dream
#   ./sync.sh build      the same, then build dream.fwsc and push it to the repo as builds/dream-dev.fwsc
#   ./sync.sh watch      check GitHub every minute; when there is new code: sync, build and push the build
#   ./sync.sh host       the same as sync, then build the host simulator and run the tests
#
# Settings (environment): FM1=~/fm1-base  JIELI_TOOLCHAIN=~/.jieli/toolchain  AC79_SDK=~/fw-AC79_AIoT_SDK
#                         PUSH=0 builds without pushing   EVERY=60 seconds between checks in watch mode
set -euo pipefail
HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
FM1="${FM1:-$HOME/fm1-base}"
APP="$FM1/dream"
OUT="$APP/build/dream.fwsc"

check_fm1() {
  [ -d "$FM1/tools" ] || { echo "no fm1-base at $FM1: git clone --recursive https://github.com/charlesvestal/fm1-base $FM1"; exit 1; }
  # both flash chips: fm1-base must know the newer UC25HQ80 (JEDEC B36014), or saves on newer units stay in RAM
  grep -q "0xB36014" "$FM1/device/fm1_flash_ok.h" 2>/dev/null || {
    echo "your fm1-base is too old for newer FM-1 units. Update it first:"
    echo "  git -C $FM1 pull && git -C $FM1 submodule update --init --recursive"; exit 1; }
}

pull() { git -C "$HERE" pull --ff-only -q || echo "(git pull failed: using the code as it is)"; }

copy() {                                   # this repo's dream/ into fm1-base/dream, keeping the build output
  mkdir -p "$APP"
  find "$APP" -mindepth 1 -maxdepth 1 ! -name build ! -name web -exec rm -rf {} +
  cp -r "$HERE/dream/." "$APP/"
  echo "synced: D.R.E.A.M $(git -C "$HERE" log -1 --format='%h %s')"
}

fonts() { export X0X_FONTSET=chakra X0X_FONT_DIRS="$APP/fonts"; }   # the screen's fonts: Chakra Petch

build() {
  fonts
  rm -f "$OUT"
  echo "building with JIELI_TOOLCHAIN=${JIELI_TOOLCHAIN:-$HOME/.jieli/toolchain} AC79_SDK=${AC79_SDK:-$HOME/fw-AC79_AIoT_SDK}"
  if ! (cd "$FM1" && JIELI_TOOLCHAIN="${JIELI_TOOLCHAIN:-$HOME/.jieli/toolchain}" \
          AC79_SDK="${AC79_SDK:-$HOME/fw-AC79_AIoT_SDK}" python3 tools/build.py dream 2>&1 | tee "$FM1/dream-build.log";
        exit "${PIPESTATUS[0]}"); then
    echo; echo "THE BUILD FAILED. The error is above (the whole output is in $FM1/dream-build.log)."
    return 1
  fi
  [ -f "$OUT" ] || { echo "the build ended without $OUT (output: $FM1/dream-build.log)"; return 1; }
  echo "built: $OUT"
}

push_build() {                             # the firmware back into the repo: builds/dream-dev.fwsc
  [ "${PUSH:-1}" = "1" ] || return 0
  local sha; sha="$(git -C "$HERE" log -1 --format=%h -- . ':!builds')"   # the code's commit, not a build's
  mkdir -p "$HERE/builds"
  if cmp -s "$OUT" "$HERE/builds/dream-dev.fwsc"; then echo "build unchanged: nothing to push"; return 0; fi
  cp "$OUT" "$HERE/builds/dream-dev.fwsc"
  echo "$sha $(date -u +%Y-%m-%dT%H:%MZ)" > "$HERE/builds/dream-dev.txt"
  git -C "$HERE" config user.name  >/dev/null || git -C "$HERE" config user.name  "saeen007"
  git -C "$HERE" config user.email >/dev/null || git -C "$HERE" config user.email "saeen007@users.noreply.github.com"
  git -C "$HERE" add builds/dream-dev.fwsc builds/dream-dev.txt
  if git -C "$HERE" diff --cached --quiet; then echo "build unchanged: nothing to push"; return 0; fi
  git -C "$HERE" commit -qm "Dev build of $sha"
  if git -C "$HERE" push -q; then echo "pushed builds/dream-dev.fwsc (code $sha)"
  else echo "could not push: run 'gh auth login' (or set up a GitHub token) in this terminal, then ./sync.sh build"; fi
}

case "${1:-}" in
  "")    check_fm1; pull; copy ;;
  build) check_fm1; pull; copy; build && push_build ;;
  host)  check_fm1; pull; copy; fonts
         (cd "$FM1" && python3 tools/build.py dream --host)
         mkdir -p "$APP/build/host/out"
         for t in "$APP"/tests/intro.txt "$APP"/tests/drums.txt "$APP"/tests/chords.txt "$APP"/tests/fx.txt "$APP"/tests/keys.txt "$APP"/tests/ui.txt "$APP"/tests/song.txt "$APP"/tests/perform.txt "$APP"/tests/lead.txt; do "$APP/build/host/dream_host" "$t" "$APP/build/host/out" | tail -1; done ;;
  watch) check_fm1
         echo "watching github.com/saeen007/Dream every ${EVERY:-60} s (Ctrl+C to stop)"
         pull; copy; build && push_build || true
         while sleep "${EVERY:-60}"; do
           git -C "$HERE" fetch -q || continue
           # new code only: the builds this script pushes itself don't start another build
           if [ -n "$(git -C "$HERE" log --format=%h HEAD..@{u} -- . ':!builds')" ]; then
             echo; echo "== new code $(date +%H:%M:%S)"
             pull; copy; build && push_build || echo "build failed: waiting for the next change"
           fi
         done ;;
  *)     echo "usage: ./sync.sh [build|watch|host]"; exit 1 ;;
esac
