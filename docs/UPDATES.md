# In-place updates and durable user data

Owner requirement: install future versions over the existing application
without uninstalling, preserving projects and user data, and check/offer
updates in the app. **This change implements the updater foundation, not
a shipped Windows/Android installer.**

## Implemented now

- Native editor defaults new saves and exports to stable per-user folders,
  separate from its executable/install directory. Windows uses
  `%LOCALAPPDATA%/TriForge/Editor/{projects,exports,settings,updates}`, Linux
  uses `$XDG_DATA_HOME/triforge-editor` or
  `$HOME/.local/share/triforge-editor`. Android platform host must supply its
  app-private filesDir when implemented. `--data-dir ABSOLUTE_PATH` supports
  explicit user-selected storage. Directories are created without deleting or
  overwriting existing files. Old projects elsewhere are untouched and can be
  opened with the existing Load path field. Native smoke mode avoids creating
  normal user-data folders unless --data-dir is provided.
- Versioned updater checks semantic numeric major/minor/patch, stable product,
  matching platform and channel, and rejects malformed, duplicate, oversized
  or wrong-platform manifests and ignores older releases.
- Updates/Aktualizácie dialog shows installed version, check state, available
  version and release notes. Configured source checks asynchronously at normal
  startup; user can click Check for updates again or dismiss an offer.
- Optional HTTPS transport (CMake `TRIFORGE_ENABLE_HTTPS_UPDATES`, default ON
  when libcurl is found): TLS peer/hostname validation, HTTPS-only protocol,
  no redirects or credentials in feed URL, bounded response and time. If
  curl is unavailable, local manifest verification still works. For a renderer
  smoke build without curl, explicitly use `-DTRIFORGE_ENABLE_HTTPS_UPDATES=OFF`.
- **No executable is downloaded or run, and Install update is disabled**
  until a production signed-package installer is configured and verified.
  The manifest is advisory, never authorization to execute code. A release
  server/URL and actual signed Windows/Android packages do not yet exist.
  Only user-configured sources are fetched; no default public endpoint,
  credentials, telemetry or GitHub token embedded in the binary.

## Manifest (text, maximum 32 KiB)

One exact platform per feed. For development, local sample
`samples/update-manifest-linux-x64.txt` is an intentionally newer mock version
and cannot install anything.

```
TFUPDATE 1
product=triforge-editor
platform=linux-x64
channel=stable
version=0.2.0
notes=Preview release notes
```

`triforge_editor_native --update-manifest samples/update-manifest-linux-x64.txt`
will check the local test feed asynchronously. For a future owner-controlled
HTTPS service, `--update-feed https://your-update-service/path` is the network
transport (a real URL must be configured by the release owner). There is no
claim this placeholder endpoint exists.

## Release packaging and future actual install

- Windows: pick one stable platform package/product identity and signing
  publisher; install per-version files or perform supported in-place installer
  upgrade. User data directory stays outside the binary install path.
- Android: maintain exactly one package/application ID and release signing key;
  monotonic versionCode; upgraded signed APK/AAB via supported OS/package-manager
  update. Never instruct uninstall/reinstall to work around signature mismatch.
- Before enabling Install, choose trust anchor and signed manifest/artifact
  policy, verify signer and package identity/version/hash in staged download,
  surface release notes and explicit consent, save current project if dirty,
  close app only with user acceptance, hand the verified installer to the
  OS. On failure retain current install and project data; test rollback and
  migration across releases. Do not silently downgrade or overwrite incompatible
  newer project settings. Preferences persistence and signed installer
  integration are additional work; existing project persistence remains
  backwards compatible.
- Release tests: install A, create and save real project, upgrade A→B without
  uninstall, reopen same project/data, deny mismatched publisher/digest,
  cancel update, simulate interrupted upgrade, retain original file bytes.
  Verify on actual Windows and Android before claiming supported.

## Verified

Linux tests: version ordering; current/newer/older; malformed/oversized,
wrong product, credential/non-HTTPS rejection; async local feed check; replacing
mock program files in a separate install directory then reopening real editor
document produces byte-identical saved project. Actual ImGui pointer tests open
Updates, run mocked available check, verify disabled Install, dismiss without
changing project. Seven additional editor/UI/localization suites pass; native
translation unit builds without warnings; optional libcurl HTTPS transport
compiled and linked, not live-tested against a production endpoint (none).

## Owner-selected GitHub latest.json release feed (implemented)

The public repository is intended for signed
Windows and Android packages. Signed installers and production update feeds are gated on platform verification.
The updater now accepts the shared `latest.json` format automatically, while
retaining compatibility with the earlier text fixture. One file carries
independent platform entries and is fetched through the same bounded HTTPS
transport. A Windows client selects only its Windows architecture; Android
selects its own APK entry, with a separate version and monotonic version_code.
The public source repository exists; no signed production release or production URL has been created.

Copy `samples/latest.example.json` as a schema example only. Replace placeholder
URLs/digests with actual assets. The parser rejects wrong package kinds,
invalid HTTPS URLs, missing Android version_code, invalid digests, unknown
fields, duplicate keys, malformed Unicode and unsupported platform entries.
Artifact descriptions are **unverified metadata**, never executable
instructions. A SHA-256 declared in an unauthenticated manifest is not a
publisher signature; the future installer must verify the OS/package signer
against the pinned publisher, package ID and installed version_code.

### Generating the feed after building the release

The local `tools/make_latest_json.py` helper computes hashes from actual
artifact bytes. The input spec can contain one or several platform entries.
Example input for the **future release repository** (replace paths and URLs):

```json
{
  "windows-x64": {
    "version": "0.2.0",
    "package_kind": "msix",
    "artifact_url": "https://example.invalid/TriForge-0.2.0-x64.msix",
    "file": "TriForge-0.2.0-x64.msix",
    "notes": "Release notes"
  },
  "android-arm64": {
    "version": "0.2.0",
    "version_code": 2,
    "package_kind": "apk",
    "artifact_url": "https://example.invalid/TriForge-0.2.0-arm64.apk",
    "file": "TriForge-0.2.0-arm64.apk",
    "notes": "Release notes"
  }
}
```

```sh
python tools/make_latest_json.py --spec release-input.json --out latest.json
# Later, update only one platform while retaining the other:
python tools/make_latest_json.py --spec next-release-input.json --base latest.json --out latest.json
```

The generator rejects stale versions, non-increasing Android version_code,
missing files and invalid metadata; it never includes local file paths,
uploads files or signs them. Once that public repository exists, upload signed
GitHub Release assets first, regenerate latest.json from the exact artifacts,
then publish the manifest last. Point both builds at the same actual raw
HTTPS URL via --update-feed (and later compile the URL into public release
packages). GitHub hosting and signed platform upgrades can be implemented
without embedding repository credentials in the app.

Validated: C++ JSON manifest tests for Windows and Android independent
versions, package kinds, hash format, Unicode, duplicate fields and malformed
feed rejection, real Update dialog with listed but unverified package.
Python generator test hashes local fixtures, refuses stale release and
version_code, and preserves unchanged platform entry. Actual device/package
installation remains pending.

### Android release-candidate gate
The [Android signature and identity verifier](../platform/android/release-tools/README.md) checks an owner-pinned certificate, Android-26-compatible signature, exact package ID and version, both ABIs, debug/testOnly flags, and unchanged APK bytes before manifest eligibility. CI tests the verifier on fixtures and attempts real SDK verification/rejection of its debug APK. A successful check alone cannot establish signed upgrade compatibility; real device tests and owner-held signing keys remain necessary.
