#!/usr/bin/env bash
# DisplayHelper one-click cross-build (macOS / Linux -> Windows x86 + x64)
# Uses Zig 0.11.0 (msvcrt target) to match the tested release build.
set -euo pipefail
ROOT="$(cd "$(dirname "$0")" && pwd)"
cd "$ROOT"

ZIG_VERSION="${ZIG_VERSION:-0.11.0}"
TOOLS="$ROOT/.tools"
CACHE="$ROOT/.cache/zig"
mkdir -p "$TOOLS" "$CACHE/global" "$CACHE/local" dist

if [ -n "${ZIG_BIN:-}" ]; then
  ZIG="$ZIG_BIN"
elif [ -x "$TOOLS/ziglang/zig" ]; then
  ZIG="$TOOLS/ziglang/zig"
elif command -v zig >/dev/null 2>&1; then
  ZIG="$(command -v zig)"
else
  echo "[*] Zig not found. Installing ziglang==$ZIG_VERSION into .tools/ ..."
  # Tsinghua mirror is fast in CN; override with PIP_INDEX_URL if needed.
  python3 -m pip install --quiet --disable-pip-version-check --no-cache-dir \
    --target "$TOOLS" -i "${PIP_INDEX_URL:-https://pypi.tuna.tsinghua.edu.cn/simple}" \
    "ziglang==$ZIG_VERSION"
  ZIG="$TOOLS/ziglang/zig"
fi
if [ ! -x "$ZIG" ]; then
  echo "[ERROR] zig executable not found: $ZIG" >&2
  exit 1
fi
VER="$("$ZIG" version 2>/dev/null || true)"
case "$VER" in
  0.11.*) ;;
  *) echo "[ERROR] This release must be built with Zig 0.11.x (msvcrt target); found: ${VER:-unknown}." >&2
     echo "        Set ZIG_BIN=/path/to/zig-0.11 or unset it to let the script install 0.11.0." >&2
     exit 1 ;;
esac
export ZIG_GLOBAL_CACHE_DIR="$CACHE/global"
export ZIG_LOCAL_CACHE_DIR="$CACHE/local"
echo "[*] Using $ZIG ($VER)"

COMMON=(-std=c++17 -O2 -s -DKKR_WINMAIN_WRAPPER -Wl,--subsystem,windows -Wl,--entry=WinMainCRTStartup)
LIBS=(-lpsapi -lversion -luser32 -lgdi32 -lshell32 -ladvapi32 -static)

echo "[*] Building x86: dist/DisplayHelper.exe"
"$ZIG" c++ -target x86-windows-gnu "${COMMON[@]}" src/main.cpp -o dist/DisplayHelper.exe "${LIBS[@]}"

echo "[*] Building x64: dist/DisplayHelper_x64.exe"
"$ZIG" c++ -target x86_64-windows-gnu "${COMMON[@]}" src/main.cpp -o dist/DisplayHelper_x64.exe "${LIBS[@]}"

rm -f dist/main.lib
cp README.md CHANGELOG.md dist/
python3 - <<'PY'
import hashlib, pathlib, zipfile
root = pathlib.Path('.')
dist = root / 'dist'
for name in ('DisplayHelper.exe', 'DisplayHelper_x64.exe'):
    p = dist / name
    h = hashlib.sha256(p.read_bytes()).hexdigest()
    (dist / (name + '.sha256.txt')).write_text(f'{h}  {name}\n', encoding='utf-8')
    print(f'[*] {name}: {p.stat().st_size} bytes  sha256={h}')
files = ['DisplayHelper.exe', 'DisplayHelper_x64.exe', '使用说明.txt', 'README.md', 'DETECTION.md', 'CHANGELOG.md',
         'DisplayHelper.exe.sha256.txt', 'DisplayHelper_x64.exe.sha256.txt']
zpath = dist / 'DisplayHelper-1.11.zip'
with zipfile.ZipFile(zpath, 'w', zipfile.ZIP_DEFLATED) as z:
    for f in files:
        z.write(dist / f, arcname=f)
print(f'[*] Packaged {zpath} ({zpath.stat().st_size} bytes)')
PY
echo "[OK] Build complete. Output: dist/DisplayHelper.exe, dist/DisplayHelper_x64.exe, dist/DisplayHelper-1.11.zip"
