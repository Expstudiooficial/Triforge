# Android release-candidate identity and signature gate

A CI debug APK is **not** a production release. The owner must manage a permanent Android signing key, keep its private material out of GitHub source and chat, and pin the trusted signing certificate's public SHA-256 fingerprint using a separately trusted copy. Current package ID is `com.expstudio.triforge`; stable upgrades require the same signer and a strictly increasing versionCode. Existing CI debug builds can have different signer keys, so cannot generally be upgraded in-place; export user projects before changing from debug to release.

This standalone Python gate uses the official installed Android SDK Build Tools `apksigner verify --verbose --print-certs --min-sdk-version 26`, and `aapt2 dump badging` + `aapt2 dump xmltree`, on an exact candidate APK. It expects one pinned signer, verified v2 signature, package/version identity, minSdk 26, both promised ABI libraries, no debuggable/testOnly flags, newer numerical release version and Android code, and unchanged candidate bytes. It prints a JSON qualification report and file digest for the existing latest.json release generator. It never signs, downloads, installs, uploads, changes a key, or writes any feed. The previous version/code must come from the last verified production release (code 0 only for the first).

```sh
python3 verify_android_candidate.py \
  --apk /path/to/signed-release.apk \
  --apksigner "$ANDROID_HOME/build-tools/35.0.0/apksigner" \
  --aapt2 "$ANDROID_HOME/build-tools/35.0.0/aapt2" \
  --certificate-sha256 OWNER_PINNED_PUBLIC_CERT_FINGERPRINT \
  --version 0.9.1 --version-code 15 \
  --previous-version 0.9.0 --previous-version-code 14
```

Only after this gate passes and real supported device upgrade tests preserve projects, and the owner has authorized the signed release, use the existing `editor/tools/make_latest_json.py` with the exact deployed asset bytes. Do not equate this signature/metadata report with a full security assessment, platform approval, runtime correctness, or actual signed in-place upgrade test. Windows code signing and production update installer remain separate gates. The public development repo stays free of credentials and production feeds remain disabled.

Verification in this environment: `python -m unittest -v` passed six fixture tests, including wrong/multiple signer, invalid signature result, debug/testOnly, version rollback, wrong package/ABI, missing files, mutation during validation, and SDK failure. Actual SDK tools and an owner-signed test APK are not available in this environment. No claim real candidate APK signature verification yet. Real SDK output shape should be checked in public CI before enabling an owner-authorized release pipeline.

Reference: [apksigner](https://developer.android.com/tools/apksigner), [aapt2](https://developer.android.com/tools/aapt2), [app signing](https://developer.android.com/studio/publish/app-signing), [application updates](https://developer.android.com/google/play/app-updates).
