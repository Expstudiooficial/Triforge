# Android emulator application smoke

This check runs the built debug APK via ADB on a **disposable x86_64 Android emulator**, not the native desktop JNI harness. It resets only the TriForge app data after confirming an emulator serial and emulator property. Never use a personal device or emulator containing projects. No API keys, internet provider requests, release signing or publication.

## Local command

```sh
# Launch an Android 35 x86_64 emulator first; install SDK platform-tools.
python3 platform/android-smoke/android_emulator_smoke.py \
  --apk platform/android/app/build/outputs/apk/debug/app-debug.apk \
  --serial emulator-5554 --disposable-emulator --output artifacts/android-smoke
```

Add `--ultra` to test the actual optional 2× SSAA selector. No fixed tap coordinates:
the script matches English widget labels and UI Automator bounds, and scrolls the actual editor
body. It verifies actual C++ project entity records via debug-only `run-as`, the onscreen entity
count, PNG screenshot CRC/filter integrity, nonblank viewport colors, changed viewport sample
pixels after Create Cube, exact restored viewport samples and entity records after Undo,
then re-creates the cube and checks exact autosave bytes survive process force-stop/relaunch
and same-signature **same-APK** reinstall. The latter is not proof of an incremented-version
production upgrade. Ultra mode additionally requires the live header to report 2× SSAA
and leaves authored project bytes untouched.

PNG screenshots and JSON results are saved to the chosen artifact directory; on failure a
best-effort screenshot, bounded crash-log subset and most recent UI XML are retained. The
script has per-command and overall deadlines (default 900 seconds, max 1800). The emulator
boot wait is bounded to 180 seconds, and all other waits are bounded. Failure or missing
acceleration is **not** converted into a passing skip. Host unit tests exercise the parsers
and synthetic PNG filters only; no local emulator result has been obtained.

```sh
python3 -m unittest discover -s platform/android-smoke -p 'test_*.py'
```

## CI integration

The public workflow includes these steps, with emulator execution gated to manual dispatch or pushes whose commit message contains `[android-smoke]` so routine edits do not repeatedly consume runner resources. Host fixtures always run. To add them to another workflow, append after `:app:assembleDebug`.
Do not run on a personal/signed-in machine. Use a standard Ubuntu x64 hosted runner with
a functional KVM device. Confirm SDK path, KVM permissions and acceleration rather than
blindly using unaccelerated emulation. The official GitHub runner reference confirms Android
hardware acceleration support for hosted Linux; individual job preflight still matters.
The official Android command-line pages describe the SDK emulator options and ADB operations.

```yaml
      - name: Host smoke fixture tests
        run: python3 -m unittest discover -s platform/android-smoke -p 'test_*.py'
      - name: Android emulator app smoke (disposable runner)
        timeout-minutes: 25
        shell: bash
        run: |
          set -euo pipefail
          sdk="${ANDROID_HOME:-${ANDROID_SDK_ROOT:-/usr/local/lib/android/sdk}}"
          manager="$(command -v sdkmanager || true)"
          if [ -z "$manager" ]; then
            manager="$sdk/cmdline-tools/latest/bin/sdkmanager"
          fi
          test -x "$manager"
          image='system-images;android-35;google_apis;x86_64'
          "$manager" --sdk_root="$sdk" --install 'platform-tools' 'emulator' "$image"
          avdmanager="$(dirname "$manager")/avdmanager"
          test -x "$avdmanager"
          export PATH="$sdk/platform-tools:$sdk/emulator:$PATH"
          test -c /dev/kvm || { echo "::error::This runner lacks /dev/kvm"; exit 1; }
          if [ ! -r /dev/kvm ] || [ ! -w /dev/kvm ]; then
            # This job's hosted VM is disposable. Grant only its runner user access.
            sudo chown "$(id -u):$(id -g)" /dev/kvm
            sudo chmod u+rw /dev/kvm
          fi
          test -r /dev/kvm && test -w /dev/kvm
          emulator -accel-check
          # Bind both modern and legacy Android tools to the same disposable AVD home.
          export ANDROID_SDK_HOME="$RUNNER_TEMP/triforge-sdk-home"
          export ANDROID_USER_HOME="$ANDROID_SDK_HOME/.android"
          export ANDROID_EMULATOR_HOME="$ANDROID_USER_HOME"
          export ANDROID_AVD_HOME="$ANDROID_USER_HOME/avd"
          mkdir -p "$ANDROID_AVD_HOME"
          printf 'no\n' | "$avdmanager" create avd --name triforge-smoke --package "$image" --device pixel_2 --path "$ANDROID_AVD_HOME/triforge-smoke.avd" --force
          test -f "$ANDROID_AVD_HOME/triforge-smoke.ini" || { echo "::error::AVD registration missing"; "$avdmanager" list avd; exit 1; }
          emulator -list-avds | grep -Fx triforge-smoke
          mkdir -p artifacts/android-smoke
          adb start-server
          emulator -avd triforge-smoke -port 5554 -no-window -no-audio -no-snapshot -no-boot-anim -gpu swiftshader -accel on -memory 3072 > artifacts/android-smoke/emulator.log 2>&1 &
          emu_pid=$!
          cleanup() {
            timeout 10s adb -s emulator-5554 emu kill || true
            kill "$emu_pid" 2>/dev/null || true
          }
          trap cleanup EXIT
          sleep 2
          kill -0 "$emu_pid" || { cat artifacts/android-smoke/emulator.log; exit 1; }
          python3 platform/android-smoke/android_emulator_smoke.py \
            --apk platform/android/app/build/outputs/apk/debug/app-debug.apk \
            --serial emulator-5554 --disposable-emulator \
            --output artifacts/android-smoke --timeout 900 --ultra
      - name: Upload emulator smoke evidence
        if: always()
        uses: actions/upload-artifact@v4
        with:
          name: triforge-android-emulator-smoke
          path: artifacts/android-smoke/
          if-no-files-found: warn
```

References:
- [Android emulator command-line options](https://developer.android.com/studio/run/emulator-commandline)
- [Android Debug Bridge](https://developer.android.com/tools/adb)
- [GitHub-hosted runners and Android acceleration](https://docs.github.com/en/actions/reference/runners/github-hosted-runners)

A successful emulator run does not establish ARM64 device stability, sustained mobile thermal
performance, hardware Vulkan rendering, production signing, or Unreal-level graphics.
