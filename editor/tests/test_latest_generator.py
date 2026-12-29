import hashlib
import json
from pathlib import Path
import sys
import tempfile
import unittest
sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
from make_latest_json import generate, atomic_write

class LatestGeneratorTests(unittest.TestCase):
    def test_hash_and_independent_update(self):
        with tempfile.TemporaryDirectory() as d:
            root = Path(d)
            (root / "editor.msix").write_bytes(b"test windows package")
            (root / "editor.apk").write_bytes(b"test android package")
            win = {"version":"0.2.0","package_kind":"msix","artifact_url":"https://example.invalid/editor.msix","file":"editor.msix"}
            android = {"version":"0.2.0","version_code":2,"package_kind":"apk","artifact_url":"https://example.invalid/editor.apk","file":"editor.apk"}
            spec = root / "release.json"
            spec.write_text(json.dumps({"windows-x64":win,"android-arm64":android}))
            out = root / "latest.json"
            atomic_write(out, generate(spec))
            previous = json.loads(out.read_text())
            self.assertEqual(previous["platforms"]["windows-x64"]["sha256"],hashlib.sha256(b"test windows package").hexdigest())
            self.assertEqual(previous["platforms"]["android-arm64"]["version_code"],2)
            (root / "editor.msix").write_bytes(b"next windows package")
            spec.write_text(json.dumps({"windows-x64":win}))
            with self.assertRaises(ValueError): generate(spec,out)
            win["version"]="0.3.0"
            spec.write_text(json.dumps({"windows-x64":win}))
            updated=json.loads(generate(spec,out))
            self.assertEqual(updated["platforms"]["android-arm64"],previous["platforms"]["android-arm64"])
            self.assertEqual(updated["platforms"]["windows-x64"]["version"],"0.3.0")
            self.assertEqual(json.loads(out.read_text()),previous)
            self.assertNotIn("file",updated["platforms"]["windows-x64"])
            android["version"]="0.3.0"
            spec.write_text(json.dumps({"android-arm64":android}))
            with self.assertRaises(ValueError): generate(spec,out)

if __name__=="__main__":
    unittest.main()
