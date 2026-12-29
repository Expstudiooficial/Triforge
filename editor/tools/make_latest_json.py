"""Generate latest.json from real local release artifacts; never signs or uploads."""
import argparse
import hashlib
import json
import os
from pathlib import Path
import re
import tempfile
from urllib.parse import urlsplit

KINDS = {
    "windows-x64": {"msix", "msi", "exe"},
    "windows-arm64": {"msix", "msi", "exe"},
    "android-arm64": {"apk"}, "android-x64": {"apk"},
    "linux-x64": {"appimage", "tar.gz"}, "linux-arm64": {"appimage", "tar.gz"},
    "macos-x64": {"pkg", "dmg"}, "macos-arm64": {"pkg", "dmg"},
}

def version_tuple(text):
    if not isinstance(text, str) or not re.fullmatch(r"(?:0|[1-9][0-9]{0,5})\.(?:0|[1-9][0-9]{0,5})\.(?:0|[1-9][0-9]{0,5})", text):
        raise ValueError("version must be numeric major.minor.patch")
    return tuple(map(int, text.split(".")))

def validate(platform, entry):
    allowed = {"version", "package_kind", "artifact_url", "sha256", "version_code", "notes"}
    if platform not in KINDS or not isinstance(entry, dict) or set(entry) - allowed:
        raise ValueError(f"invalid platform/fields: {platform}")
    version_tuple(entry.get("version"))
    if entry.get("package_kind") not in KINDS[platform]:
        raise ValueError(f"wrong package kind for {platform}")
    raw = entry.get("artifact_url")
    if not isinstance(raw, str) or len(raw) > 2048 or any(ord(c) < 33 or ord(c) == 127 for c in raw) or "\\" in raw or "#" in raw:
        raise ValueError("invalid artifact URL")
    url = urlsplit(raw)
    if url.scheme != "https" or not url.netloc or url.username or url.password or "@" in url.netloc or "%" in url.netloc:
        raise ValueError("artifact URL must use HTTPS without credentials")
    if not re.fullmatch("[0-9a-f]{64}", str(entry.get("sha256", ""))):
        raise ValueError("invalid SHA-256")
    notes = entry.get("notes", "")
    if not isinstance(notes, str) or len(notes.encode("utf-8")) > 4096 or any((ord(c) < 32 and c not in "\r\n\t") or ord(c) == 127 for c in notes):
        raise ValueError("invalid release notes")
    if platform.startswith("android-"):
        code = entry.get("version_code")
        if type(code) is not int or not 1 <= code <= 2100000000:
            raise ValueError("Android needs a valid version_code")
    elif "version_code" in entry:
        raise ValueError("version_code is Android-only")

def read_json(path):
    def pairs(items):
        result = {}
        for key, value in items:
            if key in result:
                raise ValueError(f"duplicate JSON key {key}")
            result[key] = value
        return result
    return json.loads(path.read_text(encoding="utf-8"), object_pairs_hook=pairs)

def generate(spec_path, base_path=None):
    spec = read_json(spec_path)
    if not isinstance(spec, dict) or not spec:
        raise ValueError("release spec must map platform to artifact inputs")
    platforms = {}
    if base_path:
        old = read_json(base_path)
        if set(old) != {"schema", "product", "channel", "platforms"} or old["schema"] != 1 or old["product"] != "triforge-editor" or old["channel"] != "stable":
            raise ValueError("invalid existing release manifest")
        platforms = dict(old["platforms"])
        for key, entry in platforms.items():
            validate(key, entry)
    for key, source in spec.items():
        if not isinstance(source, dict) or "file" not in source or "sha256" in source:
            raise ValueError("spec must supply file, not a prewritten digest")
        entry = dict(source)
        path = (spec_path.parent / entry.pop("file")).resolve()
        if not path.is_file():
            raise ValueError(f"artifact missing: {path.name}")
        digest = hashlib.sha256()
        with path.open("rb") as file:
            for chunk in iter(lambda: file.read(1024 * 1024), b""):
                digest.update(chunk)
        entry["sha256"] = digest.hexdigest()
        validate(key, entry)
        if key in platforms:
            old = platforms[key]
            if entry != old and version_tuple(entry["version"]) <= version_tuple(old["version"]):
                raise ValueError("changed artifact needs a strictly newer version")
            if entry != old and key.startswith("android-") and entry["version_code"] <= old["version_code"]:
                raise ValueError("Android version_code must strictly increase")
        platforms[key] = entry
    feed = {"schema": 1, "product": "triforge-editor", "channel": "stable", "platforms": platforms}
    text = json.dumps(feed, indent=2, ensure_ascii=False, sort_keys=True) + "\n"
    if len(text.encode("utf-8")) > 32768:
        raise ValueError("feed exceeds editor size limit")
    return text

def atomic_write(path, text):
    fd, filename = tempfile.mkstemp(prefix=".latest-", suffix=".tmp", dir=path.parent)
    try:
        with os.fdopen(fd, "w", encoding="utf-8", newline="\n") as out:
            out.write(text)
        os.replace(filename, path)
    finally:
        if os.path.exists(filename):
            os.unlink(filename)

def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--spec", required=True, type=Path)
    parser.add_argument("--base", type=Path, help="existing validated latest.json; preserve other platforms")
    parser.add_argument("--out", required=True, type=Path)
    args = parser.parse_args()
    atomic_write(args.out, generate(args.spec, args.base))

if __name__ == "__main__":
    main()
