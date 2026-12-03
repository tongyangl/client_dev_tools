#!/usr/bin/env bash
set -euo pipefail

ROOT_DIR="$(cd "$(dirname "$0")/.." && pwd)"
cd "$ROOT_DIR"

SKIP_BUILD=0
for arg in "$@"; do
  case "$arg" in
    --skip-build) SKIP_BUILD=1 ;;
    *) echo "Unknown argument: $arg" >&2; exit 2 ;;
  esac
done

VERSION="$(tr -d '[:space:]' < "$ROOT_DIR/VERSION")"
if ! [[ "$VERSION" =~ ^(0|[1-9][0-9]*)\.(0|[1-9][0-9]*)\.(0|[1-9][0-9]*)$ ]]; then
  echo "Invalid VERSION '$VERSION' (expected major.minor.patch)" >&2
  exit 1
fi

if [[ "$SKIP_BUILD" -eq 0 ]]; then
  echo "==> Building DroidLens $VERSION (Release)..."
  cmake -S "$ROOT_DIR" -B "$ROOT_DIR/build" -G Ninja -DCMAKE_BUILD_TYPE=Release
  cmake --build "$ROOT_DIR/build" --target DroidLens -j
fi

BUILT_APP="$ROOT_DIR/build/DroidLens.app"
if [[ ! -d "$BUILT_APP" ]]; then
  echo "Built app not found: $BUILT_APP" >&2
  exit 1
fi

PLIST_VERSION="$(/usr/libexec/PlistBuddy -c 'Print :CFBundleShortVersionString' "$BUILT_APP/Contents/Info.plist")"
if [[ "$PLIST_VERSION" != "$VERSION" ]]; then
  echo "Version mismatch: Info.plist=$PLIST_VERSION vs VERSION=$VERSION" >&2
  exit 1
fi

STAGING_DIR="$(mktemp -d "${TMPDIR:-/tmp}/droidlens-pkg.XXXXXX")"
trap 'rm -rf "$STAGING_DIR"' EXIT

DMG_ROOT="$STAGING_DIR/dmg"
mkdir -p "$DMG_ROOT" "$ROOT_DIR/dist"
STAGED_APP="$DMG_ROOT/DroidLens.app"

echo "==> Staging bundle..."
ditto "$BUILT_APP" "$STAGED_APP"

# Bundle scrcpy-server if present (deliberately do NOT bundle adb)
SCRCPY_SERVER=""
for cand in \
  "${SCRCPY_SERVER_PATH:-}" \
  "/opt/homebrew/share/scrcpy/scrcpy-server" \
  "/usr/local/share/scrcpy/scrcpy-server"; do
  if [[ -n "$cand" && -f "$cand" ]]; then
    SCRCPY_SERVER="$cand"
    break
  fi
done
if [[ -n "$SCRCPY_SERVER" ]]; then
  mkdir -p "$STAGED_APP/Contents/Resources"
  cp -f "$SCRCPY_SERVER" "$STAGED_APP/Contents/Resources/scrcpy-server"
  echo "==> Bundled scrcpy-server from $SCRCPY_SERVER"
else
  echo "WARNING: scrcpy-server not found; continuing without embedded scrcpy-server" >&2
fi

MACDEPLOYQT="$(command -v macdeployqt || true)"
if [[ -z "$MACDEPLOYQT" ]]; then
  for cand in /opt/homebrew/opt/qtbase/bin/macdeployqt /opt/homebrew/bin/macdeployqt /usr/local/opt/qtbase/bin/macdeployqt; do
    if [[ -x "$cand" ]]; then
      MACDEPLOYQT="$cand"
      break
    fi
  done
fi
if [[ -z "$MACDEPLOYQT" ]]; then
  echo "macdeployqt not found" >&2
  exit 1
fi

echo "==> Running macdeployqt..."
"$MACDEPLOYQT" "$STAGED_APP" -always-overwrite

echo "==> Running Python BFS dependency closure rewrite..."
python3 - "$STAGED_APP" <<'PYEOF'
import os
import shutil
import subprocess
import sys
from collections import deque

app_dir = os.path.abspath(sys.argv[1])
contents_dir = os.path.join(app_dir, "Contents")
macos_dir = os.path.join(contents_dir, "MacOS")
fw_dir = os.path.join(contents_dir, "Frameworks")
plugins_dir = os.path.join(contents_dir, "PlugIns")
os.makedirs(fw_dir, exist_ok=True)

SYSTEM_PREFIXES = ("/System/", "/usr/lib/")
FORBIDDEN_PREFIXES = ("/opt/homebrew", "/usr/local", "/Users/")

def run(cmd, check=True):
    return subprocess.run(cmd, stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True, check=check)

def is_macho(path):
    if not os.path.isfile(path) or os.path.islink(path):
        return False
    out = run(["file", "-b", path], check=False).stdout
    return "Mach-O" in out

def otool_deps(path):
    out = run(["otool", "-L", path]).stdout.splitlines()[1:]
    deps = []
    for line in out:
        line = line.strip()
        if not line:
            continue
        dep = line.split(" (", 1)[0].strip()
        deps.append(dep)
    return deps

def otool_rpaths(path):
    out = run(["otool", "-l", path]).stdout.splitlines()
    rpaths = []
    for i, line in enumerate(out):
        if "cmd LC_RPATH" in line:
            for j in range(i + 1, min(i + 6, len(out))):
                if "path " in out[j]:
                    rpaths.append(out[j].split("path ", 1)[1].split(" (offset", 1)[0].strip())
                    break
    return rpaths

def resolve_dep(dep, owner_path):
    if dep.startswith(SYSTEM_PREFIXES):
        return None
    if dep.startswith("@executable_path/") or dep.startswith("@loader_path/"):
        return None
    if dep.startswith("@rpath/"):
        rel = dep[len("@rpath/"):]
        # Check if already bundled in Contents/Frameworks
        if os.path.exists(os.path.join(fw_dir, rel)):
            return None
        # Search owner rpaths and Homebrew locations
        search_roots = otool_rpaths(owner_path) + [
            "/opt/homebrew/lib",
            "/opt/homebrew/opt/qtbase/lib",
            "/opt/homebrew/opt/ffmpeg/lib",
            "/usr/local/lib",
        ]
        for root in search_roots:
            if root.startswith("@"):
                continue
            cand = os.path.join(root, rel)
            if os.path.exists(cand):
                return os.path.realpath(cand)
        return None
    if os.path.isabs(dep) and os.path.exists(dep):
        return os.path.realpath(dep)
    return None

def collect_machos():
    found = []
    for base in (macos_dir, fw_dir, plugins_dir):
        if not os.path.exists(base):
            continue
        for root, _, files in os.walk(base):
            for fn in files:
                p = os.path.join(root, fn)
                if is_macho(p):
                    found.append(p)
    return found

queue = deque(collect_machos())
visited = set()

while queue:
    binary = queue.popleft()
    real_bin = os.path.realpath(binary)
    if real_bin in visited:
        continue
    visited.add(real_bin)
    os.chmod(binary, os.stat(binary).st_mode | 0o200)

    # Remove forbidden RPATHs
    rpaths = otool_rpaths(binary)
    for rp in rpaths:
        if any(rp.startswith(p) for p in FORBIDDEN_PREFIXES):
            run(["install_name_tool", "-delete_rpath", rp, binary], check=False)

    # Ensure @executable_path/../Frameworks rpath
    rpaths = otool_rpaths(binary)
    if "@executable_path/../Frameworks" not in rpaths:
        run(["install_name_tool", "-add_rpath", "@executable_path/../Frameworks", binary], check=False)

    # Normalize framework own LC_ID_DYLIB if this binary is inside Contents/Frameworks/<Name>.framework
    if ".framework/" in binary and binary.startswith(fw_dir):
        rel_fw = os.path.relpath(binary, fw_dir)
        run(["install_name_tool", "-id", f"@rpath/{rel_fw}", binary], check=False)

    for dep in otool_deps(binary):
        if dep.startswith(SYSTEM_PREFIXES):
            continue
        # Skip self-id if basename matches
        if os.path.basename(dep) == os.path.basename(binary) and dep.startswith("@"):
            continue
        # If dep points to a .framework already bundled in Contents/Frameworks, just rewrite to @rpath/<Name>.framework/...
        if ".framework/" in dep:
            fw_idx = dep.rfind(".framework/")
            fw_start = dep.rfind("/", 0, fw_idx) + 1
            rel_fw = dep[fw_start:]
            if os.path.exists(os.path.join(fw_dir, rel_fw)):
                new_ref = f"@rpath/{rel_fw}"
                if dep != new_ref:
                    run(["install_name_tool", "-change", dep, new_ref, binary], check=False)
                continue
        resolved = resolve_dep(dep, binary)
        if resolved is None:
            continue
        if resolved.startswith(app_dir):
            continue

        base_name = os.path.basename(dep) if not dep.startswith("@") else os.path.basename(resolved)
        dst_path = os.path.join(fw_dir, base_name)
        if not os.path.exists(dst_path):
            shutil.copy2(resolved, dst_path)
            os.chmod(dst_path, 0o755)
            run(["install_name_tool", "-id", f"@rpath/{base_name}", dst_path], check=False)
            queue.append(dst_path)

        new_ref = f"@rpath/{base_name}"
        if dep != new_ref:
            run(["install_name_tool", "-change", dep, new_ref, binary], check=False)

# Normalize IDs of top-level dylibs in Frameworks/
for fn in os.listdir(fw_dir):
    p = os.path.join(fw_dir, fn)
    if fn.endswith(".dylib") and is_macho(p):
        os.chmod(p, os.stat(p).st_mode | 0o200)
        run(["install_name_tool", "-id", f"@rpath/{fn}", p], check=False)

# Verification pass: assert zero external /opt/homebrew, /usr/local, /Users/ leaks
leaks = []
for binary in collect_machos():
    for dep in otool_deps(binary):
        if any(dep.startswith(p) for p in FORBIDDEN_PREFIXES):
            leaks.append(f"DEP leak in {binary}: {dep}")
    for rp in otool_rpaths(binary):
        if any(rp.startswith(p) for p in FORBIDDEN_PREFIXES):
            leaks.append(f"RPATH leak in {binary}: {rp}")

if leaks:
    print("FATAL: External path leaks detected:", file=sys.stderr)
    for l in leaks:
        print("  " + l, file=sys.stderr)
    sys.exit(1)

print(f"Verified {len(collect_machos())} Mach-O binaries with zero external path leaks.")
PYEOF

echo "==> Ad-hoc signing bottom-up..."
while IFS= read -r -d '' bin; do
  codesign --force --sign - "$bin"
done < <(find "$STAGED_APP/Contents/PlugIns" "$STAGED_APP/Contents/Frameworks" \
  -type f \( -name '*.dylib' -o -name '*.so' \) -print0 2>/dev/null)

while IFS= read -r -d '' fw; do
  codesign --force --sign - "$fw"
done < <(find "$STAGED_APP/Contents/Frameworks" -maxdepth 1 -type d -name '*.framework' -print0 2>/dev/null)

codesign --force --sign - "$STAGED_APP"
codesign --verify --deep --strict "$STAGED_APP"
echo "==> Signature verification passed."

echo "==> Clean-HOME smoke test (--check-env)..."
CLEAN_HOME="$STAGING_DIR/clean_home"
mkdir -p "$CLEAN_HOME"
set +e
SMOKE_OUT="$(HOME="$CLEAN_HOME" "$STAGED_APP/Contents/MacOS/DroidLens" --check-env 2>&1)"
SMOKE_RC=$?
set -e
echo "$SMOKE_OUT"
if [[ "$SMOKE_RC" -ne 0 && "$SMOKE_RC" -ne 1 ]]; then
  echo "Smoke test crashed with unexpected exit code $SMOKE_RC" >&2
  exit 1
fi
if ! grep -q "ffmpeg_hw" <<< "$SMOKE_OUT"; then
  echo "Smoke test output missing expected ffmpeg_hw check" >&2
  exit 1
fi

ln -s /Applications "$DMG_ROOT/Applications"
OUT_DMG="$ROOT_DIR/dist/DroidLens-${VERSION}-arm64.dmg"
rm -f "$OUT_DMG"

echo "==> Creating compressed DMG: $OUT_DMG"
hdiutil create \
  -volname "DroidLens $VERSION" \
  -srcfolder "$DMG_ROOT" \
  -ov \
  -format UDZO \
  -imagekey zlib-level=9 \
  "$OUT_DMG"

SHA="$(shasum -a 256 "$OUT_DMG" | awk '{print $1}')"
SIZE="$(stat -f%z "$OUT_DMG")"
echo "==> Done!"
echo "DMG:    $OUT_DMG"
echo "Size:   $SIZE bytes"
echo "SHA256: $SHA"
