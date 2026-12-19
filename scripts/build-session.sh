#!/usr/bin/env bash
# Isolate USB-enabled builds from the standard build and from one another.
set -eo pipefail
cd "$(dirname "$0")/.."
source scripts/esp-env.sh
set -u
case "${1:-}" in
    '') stage="$PWD/.tools/session" ;;
    --preview|--river-probe) stage="$PWD/.tools/session-preview" ;;
    --daily|--stage-daily) stage="$PWD/.tools/daily" ;;
    *) echo 'Usage: bash scripts/build-session.sh [--preview|--river-probe|--daily|--stage-daily]' >&2; exit 2 ;;
esac
project="$stage/projects/christmas_ai"
python - "$stage" <<'PY'
from pathlib import Path
import filecmp
import shutil
import sys

root = Path.cwd()
stage = Path(sys.argv[1])
app = Path('projects/christmas_ai')
target = stage / app
if any(p.is_symlink() for p in (stage, stage/'projects', target, target/'build')):
    raise SystemExit('Invalid session workspace')
target.mkdir(parents=True, exist_ok=True)
for name in ('.tools/vibe', 'sdk', 'artifacts/media', 'node_modules'):
    link = stage / name
    link.parent.mkdir(exist_ok=True, parents=True)
    if not link.exists():
        link.symlink_to(root / name, target_is_directory=True)
    if link.resolve() != (root / name).resolve():
        raise SystemExit('Unexpected session dependency')

def sync(src, dest):
    if dest.is_symlink() or not dest.resolve().is_relative_to(stage):
        raise SystemExit('Invalid session input')
    dest.parent.mkdir(parents=True, exist_ok=True)
    if not dest.exists() or not filecmp.cmp(src, dest, shallow=False):
        shutil.copy2(src, dest)

for name in ('CMakeLists.txt', 'sdkconfig.defaults', 'sdkconfig.application.defaults',
             'dependencies.lock', 'partitions.csv'):
    sync(root/app/name, target/name)
for folder in ('main', 'core'):
    for src in (root/app/folder).iterdir():
        if src.is_file() and not src.is_symlink() and src.suffix in ('.c', '.h', '.yml', '.py', '.txt'):
            sync(src, target/folder/src.name)
sync(root/'package-lock.json', stage/'package-lock.json')
sync(root/'sdk/ms_direct/session.defaults', target/'usb-session.defaults')
PY
if [[ ${1:-} == --stage-daily ]]; then exit 0; fi
export GIT_CEILING_DIRECTORIES="$stage/projects"
probe=OFF
if [[ ${1:-} == --river-probe ]]; then probe=ON; fi
idf.py -C "$project" -D IDF_TARGET=esp32s31 -D MS_RIVER_PROBE="$probe" build system-update-bundle
package="$project/build/christmas_ai-system-update.irisfw"
if [[ ${1:-} == --daily ]]; then
    python scripts/check_daily.py "$package" --usb-session
    exit
fi
python scripts/release_check.py "$package" --local
python scripts/check_layout.py "$package"
grep -aqF 'MS-GLM-USB-1' "$project/build/christmas_ai.bin"
if [[ $probe == ON ]]; then
    grep -aqF 'river_probe' "$project/build/christmas_ai.bin"
fi
echo 'Session build ready for local USB development only'
