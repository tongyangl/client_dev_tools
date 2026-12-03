#!/usr/bin/env python3
"""Generate and optionally verify DroidLens stable arm64 update manifest (latest.json)."""

import argparse
import datetime
import hashlib
import json
import os
import re
import sys
import tempfile
import urllib.parse
import urllib.request

SEMVER_RE = re.compile(r"^(0|[1-9][0-9]*)\.(0|[1-9][0-9]*)\.(0|[1-9][0-9]*)$")
OS_VER_RE = re.compile(r"^([1-9][0-9]*)\.([0-9]+)(?:\.([0-9]+))?$")

MAX_MANIFEST_BYTES = 128 * 1024
MAX_DMG_BYTES = 1024 * 1024 * 1024
MAX_NOTES_CHARS = 32000
MAX_NOTES_LINES = 512
CHUNK_SIZE = 64 * 1024


def validate_https_url(raw_url: str, require_dmg: bool = True) -> str:
    parsed = urllib.parse.urlsplit(raw_url.strip())
    if parsed.scheme.lower() != "https" or not parsed.netloc:
        raise ValueError(f"download_url must be a valid https:// URL: {raw_url}")
    if parsed.username or parsed.password:
        raise ValueError("download_url must not contain embedded credentials")
    if parsed.fragment:
        raise ValueError("download_url must not contain a fragment")
    if require_dmg and not parsed.path.lower().endswith(".dmg"):
        raise ValueError("download_url must point directly to a .dmg file")
    return raw_url.strip()


def parse_os_tuple(os_ver: str) -> tuple[int, int, int]:
    m = OS_VER_RE.match(os_ver.strip())
    if not m:
        raise ValueError(f"Invalid minimum_os version: {os_ver}")
    return int(m.group(1)), int(m.group(2)), int(m.group(3) or 0)


def sha256_file(path: str) -> tuple[int, str]:
    h = hashlib.sha256()
    total = 0
    with open(path, "rb") as f:
        while True:
            chunk = f.read(CHUNK_SIZE)
            if not chunk:
                break
            total += len(chunk)
            if total > MAX_DMG_BYTES:
                raise ValueError("DMG exceeds 1 GiB limit")
            h.update(chunk)
    return total, h.hexdigest().lower()


class StrictHttpsRedirectHandler(urllib.request.HTTPRedirectHandler):
    def redirect_request(self, req, fp, code, msg, headers, newurl):
        validate_https_url(newurl, require_dmg=False)
        new_req = super().redirect_request(req, fp, code, msg, headers, newurl)
        if new_req is not None:
            new_req.add_header("Accept-Encoding", "identity")
        return new_req


def verify_remote_dmg(url: str, expected_size: int, expected_sha256: str) -> None:
    opener = urllib.request.build_opener(StrictHttpsRedirectHandler())
    req = urllib.request.Request(url, headers={"Accept-Encoding": "identity", "User-Agent": "DroidLens-ReleaseTool/1.0"})
    h = hashlib.sha256()
    total = 0
    with opener.open(req, timeout=60) as resp:
        while True:
            chunk = resp.read(CHUNK_SIZE)
            if not chunk:
                break
            total += len(chunk)
            if total > MAX_DMG_BYTES or total > expected_size:
                raise ValueError(f"Remote DMG size exceeded expected {expected_size} bytes")
            h.update(chunk)
    if total != expected_size:
        raise ValueError(f"Remote DMG size mismatch: expected {expected_size}, got {total}")
    actual_sha = h.hexdigest().lower()
    if actual_sha != expected_sha256:
        raise ValueError(f"Remote DMG SHA-256 mismatch: expected {expected_sha256}, got {actual_sha}")


def atomic_write(dest_path: str, data: bytes) -> None:
    os.makedirs(os.path.dirname(dest_path), exist_ok=True)
    fd, tmp_path = tempfile.mkstemp(prefix=".latest.", suffix=".tmp", dir=os.path.dirname(dest_path))
    try:
        with os.fdopen(fd, "wb") as f:
            f.write(data)
            f.flush()
            os.fsync(f.fileno())
        os.replace(tmp_path, dest_path)
    except Exception:
        if os.path.exists(tmp_path):
            os.unlink(tmp_path)
        raise


def main() -> int:
    repo_root = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
    parser = argparse.ArgumentParser(description="Create DroidLens latest.json update manifest")
    parser.add_argument("--version", default="", help="Override VERSION file")
    parser.add_argument("--dmg", default="", help="Path to built arm64 DMG")
    parser.add_argument("--download-url", required=True, help="Direct HTTPS URL to the hosted DMG")
    parser.add_argument("--minimum-os", default="13.0", help="Minimum macOS version (>= 13.0)")
    parser.add_argument("--release-notes", default="", help="Inline release notes text")
    parser.add_argument("--release-notes-file", default="", help="Path to UTF-8 release notes file")
    parser.add_argument(
        "--output",
        default=os.path.join(repo_root, "dist/updates/droidlens/stable/macos/arm64/latest.json"),
        help="Destination manifest JSON path",
    )
    parser.add_argument("--verify-remote", action="store_true", help="Stream remote DMG and verify size/SHA-256")
    args = parser.parse_args()

    version = args.version.strip()
    if not version:
        with open(os.path.join(repo_root, "VERSION"), "r", encoding="utf-8") as f:
            version = f.read().strip()
    if not SEMVER_RE.match(version):
        raise ValueError(f"Invalid strict semver VERSION: {version}")

    if parse_os_tuple(args.minimum_os) < (13, 0, 0):
        raise ValueError("minimum_os must be >= 13.0")

    download_url = validate_https_url(args.download_url, require_dmg=True)

    dmg_path = args.dmg or os.path.join(repo_root, f"dist/DroidLens-{version}-arm64.dmg")
    if not os.path.isfile(dmg_path):
        raise FileNotFoundError(f"DMG file not found: {dmg_path}")
    expected_name = f"DroidLens-{version}-arm64.dmg"
    if os.path.basename(dmg_path) != expected_name:
        raise ValueError(f"DMG filename must be '{expected_name}', got '{os.path.basename(dmg_path)}'")

    size, sha256 = sha256_file(dmg_path)
    if size <= 0 or size > MAX_DMG_BYTES:
        raise ValueError(f"Invalid DMG size: {size}")

    notes = args.release_notes
    if args.release_notes_file:
        with open(args.release_notes_file, "r", encoding="utf-8") as f:
            notes = f.read()
    notes = notes.strip()
    if not notes:
        raise ValueError("release_notes must be non-empty")
    if len(notes) > MAX_NOTES_CHARS or (notes.count("\n") + 1) >= MAX_NOTES_LINES:
        raise ValueError("release_notes exceeds 32000 chars or 512 lines limit")

    if args.verify_remote:
        print(f"==> Verifying remote DMG at {download_url} ...")
        verify_remote_dmg(download_url, size, sha256)
        print("==> Remote DMG size & SHA-256 match local artifact.")

    manifest = {
        "schema_version": 1,
        "product_id": "droidlens",
        "channel": "stable",
        "platform": "macos",
        "arch": "arm64",
        "version": version,
        "minimum_os": args.minimum_os.strip(),
        "download_url": download_url,
        "release_notes": notes,
        "size": size,
        "sha256": sha256,
        "published_at": datetime.datetime.now(datetime.timezone.utc).strftime("%Y-%m-%dT%H:%M:%SZ"),
    }

    encoded = (json.dumps(manifest, ensure_ascii=False, indent=2) + "\n").encode("utf-8")
    if len(encoded) > MAX_MANIFEST_BYTES:
        raise ValueError("Generated manifest exceeds 128 KiB limit")

    atomic_write(args.output, encoded)
    print(f"==> Wrote update manifest: {args.output} ({len(encoded)} bytes)")
    return 0


if __name__ == "__main__":
    try:
        sys.exit(main())
    except Exception as exc:
        print(f"ERROR: {exc}", file=sys.stderr)
        sys.exit(1)
