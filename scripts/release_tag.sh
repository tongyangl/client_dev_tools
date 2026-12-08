#!/usr/bin/env bash
set -euo pipefail

ROOT_DIR="$(cd "$(dirname "$0")/.." && pwd)"
cd "$ROOT_DIR"

SKIP_BUILD=0
DRY_RUN=0
DRAFT=0
PRERELEASE=0
NOTES_INLINE=""
NOTES_FILE=""
REPO_OVERRIDE=""

usage() {
  cat <<'EOF'
Usage: ./scripts/release_tag.sh [options]

Local build + test + self-contained DMG packaging + git tag + GitHub Release.

Options:
  --notes "<text>"       Release notes text
  --notes-file <path>    Path to UTF-8 release notes file
  --skip-build           Reuse existing build/DroidLens.app & dist/DroidLens-<VER>-arm64.dmg
  --draft                Create GitHub Release as draft
  --prerelease           Mark GitHub Release as pre-release
  --dry-run              Run build/test/package/manifest only; do not push tag or publish release
  --repo <owner/repo>    Override GitHub repository parsed from origin remote
  -h, --help             Show this help message
EOF
}

while [[ $# -gt 0 ]]; do
  case "$1" in
    --notes)
      NOTES_INLINE="${2:-}"
      shift 2
      ;;
    --notes-file)
      NOTES_FILE="${2:-}"
      shift 2
      ;;
    --skip-build)
      SKIP_BUILD=1
      shift
      ;;
    --draft)
      DRAFT=1
      shift
      ;;
    --prerelease)
      PRERELEASE=1
      shift
      ;;
    --dry-run)
      DRY_RUN=1
      shift
      ;;
    --repo)
      REPO_OVERRIDE="${2:-}"
      shift 2
      ;;
    -h|--help)
      usage
      exit 0
      ;;
    *)
      echo "Unknown option: $1" >&2
      usage >&2
      exit 2
      ;;
  esac
done

# 1. Validate VERSION
VERSION="$(tr -d '[:space:]' < "$ROOT_DIR/VERSION")"
if ! [[ "$VERSION" =~ ^(0|[1-9][0-9]*)\.(0|[1-9][0-9]*)\.(0|[1-9][0-9]*)$ ]]; then
  echo "ERROR: Invalid VERSION '$VERSION' (expected major.minor.patch)" >&2
  exit 1
fi
TAG="v${VERSION}"

# 2. Resolve GitHub owner/repo from origin remote
if [[ -n "$REPO_OVERRIDE" ]]; then
  REPO="$REPO_OVERRIDE"
else
  ORIGIN_URL="$(git remote get-url origin 2>/dev/null || true)"
  if [[ "$ORIGIN_URL" =~ github\.com[:/]([^/]+/[^/.]+)(\.git)?$ ]]; then
    REPO="${BASH_REMATCH[1]}"
  else
    echo "ERROR: Cannot parse GitHub owner/repo from origin URL '$ORIGIN_URL'. Pass --repo owner/repo." >&2
    exit 1
  fi
fi

FEED_URL="https://github.com/${REPO}/releases/latest/download/latest.json"
DOWNLOAD_URL="https://github.com/${REPO}/releases/download/${TAG}/DroidLens-${VERSION}-arm64.dmg"
DMG_PATH="$ROOT_DIR/dist/DroidLens-${VERSION}-arm64.dmg"
MANIFEST_PATH="$ROOT_DIR/dist/updates/droidlens/stable/macos/arm64/latest.json"

echo "==> Release Target: ${REPO} @ ${TAG} (VERSION=${VERSION})"

# 3. Ensure clean working tree & unique tag (unless dry-run)
if [[ "$DRY_RUN" -eq 0 ]]; then
  if ! git diff --quiet || ! git diff --cached --quiet; then
    echo "ERROR: Working tree has uncommitted changes. Commit or stash before releasing." >&2
    git status -s >&2
    exit 1
  fi

  if git rev-parse -q --verify "refs/tags/${TAG}" >/dev/null; then
    echo "ERROR: Local tag '${TAG}' already exists. Bump VERSION before releasing." >&2
    exit 1
  fi

  if git ls-remote --tags origin "refs/tags/${TAG}" | grep -q "${TAG}"; then
    echo "ERROR: Remote tag '${TAG}' already exists on origin. Bump VERSION before releasing." >&2
    exit 1
  fi

  if ! command -v gh >/dev/null 2>&1; then
    echo "ERROR: GitHub CLI (gh) not found. Install via: brew install gh" >&2
    exit 1
  fi

  if ! gh auth status >/dev/null 2>&1; then
    echo "ERROR: GitHub CLI is not authenticated. Run: gh auth login" >&2
    exit 1
  fi
fi

# 4. Prepare release notes temp file
TMP_DIR="$(mktemp -d "${TMPDIR:-/tmp}/droidlens-release.XXXXXX")"
trap 'rm -rf "$TMP_DIR"' EXIT
RESOLVED_NOTES_FILE="$TMP_DIR/release_notes.md"

if [[ -n "$NOTES_FILE" ]]; then
  if [[ ! -f "$NOTES_FILE" ]]; then
    echo "ERROR: Release notes file not found: $NOTES_FILE" >&2
    exit 1
  fi
  cp "$NOTES_FILE" "$RESOLVED_NOTES_FILE"
elif [[ -n "$NOTES_INLINE" ]]; then
  printf '%s\n' "$NOTES_INLINE" > "$RESOLVED_NOTES_FILE"
else
  PREV_TAG="$(git describe --tags --abbrev=0 2>/dev/null || true)"
  {
    echo "## DroidLens ${TAG}"
    echo ""
    if [[ -n "$PREV_TAG" ]]; then
      echo "### Changes since ${PREV_TAG}"
      git log "${PREV_TAG}..HEAD" --pretty=format:"- %s (%h)"
      echo ""
    else
      echo "### Highlights"
      git log -n 20 --pretty=format:"- %s (%h)"
      echo ""
    fi
  } > "$RESOLVED_NOTES_FILE"
fi

# 5. Build, run 24 unit tests, and package self-contained DMG
if [[ "$SKIP_BUILD" -eq 0 ]]; then
  echo "==> Configuring & building Release (with baked update feed URL)..."
  cmake -S "$ROOT_DIR" -B "$ROOT_DIR/build" -G Ninja \
    -DCMAKE_BUILD_TYPE=Release \
    -DDROIDLENS_UPDATE_FEED_URL="$FEED_URL"
  cmake --build "$ROOT_DIR/build" -j

  echo "==> Running unit tests (ctest)..."
  ctest --test-dir "$ROOT_DIR/build" --output-on-failure

  echo "==> Packaging self-contained arm64 DMG..."
  "$ROOT_DIR/scripts/package_dmg.sh" --skip-build
else
  if [[ ! -f "$DMG_PATH" ]]; then
    echo "ERROR: --skip-build specified, but DMG not found at: $DMG_PATH" >&2
    exit 1
  fi
  echo "==> Reusing existing DMG: $DMG_PATH"
fi

# 6. Generate update manifest (latest.json)
echo "==> Generating update manifest..."
"$ROOT_DIR/scripts/create_update_manifest.py" \
  --version "$VERSION" \
  --dmg "$DMG_PATH" \
  --download-url "$DOWNLOAD_URL" \
  --release-notes-file "$RESOLVED_NOTES_FILE" \
  --output "$MANIFEST_PATH"

GH_ARGS=(
  release create "$TAG"
  "$DMG_PATH"
  "${MANIFEST_PATH}#latest.json"
  --repo "$REPO"
  --title "DroidLens ${TAG}"
  --notes-file "$RESOLVED_NOTES_FILE"
)
if [[ "$DRAFT" -eq 1 ]]; then
  GH_ARGS+=(--draft)
fi
if [[ "$PRERELEASE" -eq 1 ]]; then
  GH_ARGS+=(--prerelease)
fi

if [[ "$DRY_RUN" -eq 1 ]]; then
  echo ""
  echo "==> [DRY RUN] Verification complete! Would execute:"
  echo "  git tag -a ${TAG} -F <release_notes>"
  echo "  git push origin ${TAG}"
  echo "  gh ${GH_ARGS[*]}"
  echo ""
  echo "DMG:      $DMG_PATH"
  echo "Manifest: $MANIFEST_PATH"
  exit 0
fi

# 7. Create annotated tag, push tag, and publish GitHub Release
echo "==> Creating and pushing git tag ${TAG}..."
git tag -a "$TAG" -F "$RESOLVED_NOTES_FILE"
if ! git push origin "$TAG"; then
  echo "ERROR: Failed to push tag ${TAG}; removing local tag..." >&2
  git tag -d "$TAG" >/dev/null 2>&1 || true
  exit 1
fi

echo "==> Publishing GitHub Release ${TAG}..."
gh "${GH_ARGS[@]}"

echo ""
echo "==> Release ${TAG} published successfully!"
echo "Release URL:  https://github.com/${REPO}/releases/tag/${TAG}"
echo "DMG URL:      ${DOWNLOAD_URL}"
echo "Manifest URL: ${FEED_URL}"
