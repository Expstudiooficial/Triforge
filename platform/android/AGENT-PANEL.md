# Android BYOK agent panel

The optional TriForge AI panel includes a one-turn text assistant and separate opt-in scoped editor agent controls. This guide describes the text/provider settings; see [mobile tools](MOBILE-AGENT-TOOLS.md) for multi-step tool execution. Its model catalog and supported reasoning menu are populated by the actual provider core with the entered API key. OpenAI, Gemini, Claude, Groq and explicit-owner-approved HTTPS Chat Completions-compatible endpoints are supported by the native provider library. The native provider library—not the model—determines endpoints, authentication headers and supported effort levels. Unknown effort schemas show provider default only.

The panel has English, Slovak and Czech resources. Native errors remain sanitized English. It does not expose a fabricated preference or control tool count.

## Use and build

In the Android editor, open the AI panel in the header. Choose a provider, type its own API key and approve the displayed destination. Refresh the actual model catalog and choose a discovered model; supported reasoning options are shown verbatim. Each remote inference is explicitly confirmed. The project already includes the panel and native JNI bridge; rebuild from the project root using `gradle --no-daemon -p platform/android :app:assembleDebug`. No API key is required to build or edit a scene.

## Deliberate security and scope

- Explicit connection approval displays the destination before sending the key to list available models. Custom endpoint approval is separate from the provider choice; switching requires disconnecting and a fresh key. Key entry is a password field, disabled autofill/learning, no saved view state, screenshot-protected panel. Input key bytes are cleared after native Session creation and transient key bytes are wiped on both sides of each request. Native Session clears the remaining secret when closed. The JVM/network stack/keyboard may retain temporary internal copies; no absolute memory-erasure claim is made.
- Transport verifies HTTPS with the Android platform trust and hostname checks, no custom trust or hostname verifier, no redirect following, no ambient proxy, no cache, endpoint origin/path bound to the immutable approved URL, 4 MiB response cap, connect/read timeout and 90-second operation watchdog. Network or HTTP errors are sanitized; raw error bodies are never read. No request or response logs. A disconnect cancels the in-flight transport and queues native key destruction after the serialized operation.
- Sending uses explicit confirmation with the selected model and destination; only the typed prompt is sent, no scene/project/tool data. It requests up to 2,048 output tokens; the user may incur provider charges. No automatic retries. Responses are plain selectable text, treated as untrusted display data; they cannot invoke editor/OS actions.
- The text panel is separate from the opt-in [scoped mobile editor agent](MOBILE-AGENT-TOOLS.md), which uses the shared policy/dispatcher and a bounded multi-step tool loop. No live API keys were used to validate this code.

## Validation

The local smoke compiled real native provider and JSON code into a desktop JNI library with official OpenJDK 21 headers (temporary build dependency), compiled the actual Java transport and JNI bindings with JDK compiler module, and exercised them from the JVM with synthetic responses. It verified origin/path rejection without network, initial and per-request credential byte wiping, provider session approval for custom endpoints, exact catalog/effort extraction, rejection of unsupported reasoning before transport, and a real request/response round-trip through JNI. All checks passed. No Android SDK/device was installed locally; the Activity compilation, APK startup, actual TLS requests and provider account compatibility remain pending CI/device verification.

After integrating, the host JNI smoke can be run on Linux with CMake and JDK 17+:

```sh
cmake -S platform/android/app/src/main/cpp -B build-mobile-host \
  -DTRIFORGE_RUNTIME_DIR="$PWD/runtime" -DTRIFORGE_EDITOR_DIR="$PWD/editor" \
  -DTRIFORGE_ULTRA_DIR="$PWD/extensions/ultra-rendering" \
  -DTRIFORGE_PROVIDER_DIR="$PWD/agent/providers"
cmake --build build-mobile-host --target triforge_android -j2
mkdir -p build-mobile-host/java
javac -d build-mobile-host/java \
  platform/android/app/src/main/java/com/expstudio/triforge/ProviderNative.java \
  platform/android/app/src/main/java/com/expstudio/triforge/ProviderTransport.java \
  platform/android/tests/ProviderJniSmoke.java
java -Djava.library.path="$PWD/build-mobile-host" -cp build-mobile-host/java com.expstudio.triforge.ProviderJniSmoke
```
