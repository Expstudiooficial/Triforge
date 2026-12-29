"""Reassemble the exact vendored, licensed Dear ImGui sources. No network."""
import base64, hashlib, io, json, pathlib, sys, tarfile
root=pathlib.Path(__file__).resolve().parent
destination=pathlib.Path(sys.argv[1] if len(sys.argv)>1 else root/"imgui-source").resolve()
manifest=json.loads((root/"MANIFEST.json").read_text())
sha=lambda data:hashlib.sha256(data).hexdigest()
chunks=[]
for part in manifest["parts"]:
    data=(root/part["name"]).read_text().strip().encode("ascii")
    if len(data)!=part["chars"] or sha(data)!=part["sha256"]:raise SystemExit(f"Invalid part: {part['name']}")
    chunks.append(data)
archive=base64.b64decode(b"".join(chunks),validate=True)
if len(archive)!=manifest["archive_size"] or sha(archive)!=manifest["selected_archive_sha256"]:raise SystemExit("Archive validation failed")
prefix="imgui-1.91.9b/"
with tarfile.open(fileobj=io.BytesIO(archive),mode="r:gz") as t:
    expected={prefix+name:checksum for name,checksum in manifest["files"].items()}
    entries=t.getmembers()
    if {m.name for m in entries}!=set(expected) or len(entries)!=len(expected):raise SystemExit("Unexpected archive members")
    for m in entries:
        rel=pathlib.PurePosixPath(m.name)
        if rel.is_absolute() or ".." in rel.parts or not m.isfile():raise SystemExit("Unsafe archive member")
        data=t.extractfile(m).read()
        if sha(data)!=expected[m.name]:raise SystemExit("Source checksum mismatch")
        out=destination.joinpath(*rel.parts)
        if not out.resolve().is_relative_to(destination):raise SystemExit("Unexpected path")
        out.parent.mkdir(parents=True,exist_ok=True)
        out.write_bytes(data)
print(destination/"imgui-1.91.9b")
