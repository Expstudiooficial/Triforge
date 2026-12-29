# TriForge BYOK provider core

A native C++20 library for the planned mobile editor agent panel. No provider SDKs, no bundled keys, no remote server account. The same library can run on a desktop. The model catalog is fetched with **the user's own API key** on explicit Refresh; these are API models, not the user's ChatGPT/Claude subscription models.

## Implemented

- OpenAI Models and Responses APIs; Gemini model catalog and Interactions API; Anthropic Models and Messages APIs; Groq Models and Chat Completions APIs; user-approved HTTPS Chat Completions compatible base URL. Catalogs follow documented cursor pagination with bounded pages, deduplicate returned IDs, reject malformed or duplicate-key JSON, clear previous catalog on unsuccessful refresh. Provider listings don't guarantee an individual model can perform text/tool tasks or that a subsequent inference request is entitled, and some image/embedding/realtime models appear in catalogs.
- Exact reasoning names (not renamed marketing tiers). For Claude, use each current model's returned `capabilities.effort` support flags. Gemini and Groq use documented **exact IDs**, not substring/family guesses. OpenAI fixed-response effort verified for GPT-6.3 Astra and GPT-5.5. The general model list for these providers does not expose a documented complete per-model effort enum; unknown IDs and custom providers therefore show no reasoning menu (provider defaults only). Extend the vetted table using the active provider's exact model-specific docs, not speculative aliases. On a model change, reset effort to omitted/default and never send a level not present in the selected model's returned entry.
- One-turn text request using the verified provider wire field, escaped JSON, explicit output limits and provider-specific final-text extraction. Does not expose returned reasoning content. Incomplete text and unsupported response schemas are reported as errors; error response messages are not surfaced.
- Injected transport for deterministic tests; optional actual libcurl 7.85+ transport with TLS hostname/certificate verification, HTTPS-only protocol, redirects disabled, no environment proxy, timeout and body-size limits. No request on construction. No retry on errors, so the app does not accidentally cause repeated charges.

## App integration

Add this directory through CMake and link `triforge_agent_providers`. It reuses the runtime JSON parser from `../../runtime`; when `engine_core` already exists, it links that target instead. Standalone configuration can pass `-DTRIFORGE_PROVIDER_RUNTIME_DIR=/path/to/runtime`.

Provide destination and key only through a trusted settings panel, never in the agent tool registry, plugin parameters, project files, crash logs, or transcript. Custom endpoints need host approval and a fresh key specific to that endpoint. No redirects, no userinfo, no non-HTTPS URLs. A custom host might resolve to a private network; it is an owner-configured trusted destination, never a model-selected destination. Use the actual immutable destination for the "send data to..." disclosure before user approval. Agent must not be able to change destination or refresh settings without the user.

```cpp
#include "triforge/providers.hpp"
using namespace triforge::providers;
// suppliedKey is a temporary secret entered by the owner (not a literal).
Session session(Provider::Gemini, suppliedKey);
#ifdef TRIFORGE_PROVIDER_HAS_CURL
auto catalog = session.refresh(curlTransport); // run on worker, not UI thread
// Bind catalog.models to picker; bind reasoningLevels of chosen ID to picker.
// Empty effort = provider default; never substitute a different level.
if (catalog.ok && !catalog.models.empty()) {
    auto result = session.sendText(curlTransport, catalog.models.front().id,
        "Describe the selected scene", 2048);
    // Display result.text only when result.ok; never log raw HTTP responses.
}
#endif
session.clear();
```

The `Session` owns one volatile-wiped key buffer, is non-copyable and non-movable, and keeps no persistent credentials. The caller must clear temporary key entry buffers and any OS UI copies; no claim that RAM/dumps/libcurl internals are fully erased. The session is synchronous and not thread-safe: use one worker with serialized operations, and stop/join it before destroying/clearing. Without libcurl, supply a trusted native HTTPS transport with the same limits and no logging. For Android specifically, the eventual UI needs INTERNET permission, a platform TLS-root setup or the Android networking bridge, and optional keystore-backed encryption only if the owner elects to persist the key. Until those are implemented, use session-only keys. Never place keys in public configuration, APK resources, MCP responses, or GitHub Actions.

This is the provider foundation, not a fully integrated mobile agent. Multi-turn tool conversations, provider-specific function-call schemas and thought signature replay, confirmation/audit UI, cancellation, OS credential vault integration, and Android-device/Windows verification are separate gates. The editor tool policy/registry must be the sole execution authority; a provider response is untrusted data and cannot grant permissions. User must explicitly authorize remote inference and know it can incur provider charges and share selected prompt content. No live keys or actual provider calls were made during these tests.

## Primary references (reviewed 2026-12-29)

- [OpenAI models list](https://developers.openai.com/api/reference/resources/models/methods/list)
- [OpenAI Responses and model reasoning](https://developers.openai.com/api/docs/guides/reasoning), [GPT-6.3 Astra](https://developers.openai.com/api/docs/models/gpt-6.3-astra), [GPT-5.5](https://developers.openai.com/api/docs/models/gpt-5.5)
- [Gemini models list](https://aistudio.google.com/api-reference/models/list-models), [Thinking levels](https://aistudio.google.com/docs/thinking), [Interactions quickstart](https://aistudio.google.com/docs/get-started)
- [Claude models list and capability schema](https://platform.claude.com/docs/en/api/models/list), [Effort](https://platform.claude.com/docs/en/build-with-claude/effort)
- [Groq supported models](https://console.groq.com/docs/models), [Reasoning](https://console.groq.com/docs/reasoning), [API reference](https://console.groq.com/docs/api-reference)

## Tests

`cmake -S . -B build && cmake --build build && ctest --test-dir build --output-on-failure`.

The test executable also runs directly with g++ against the runtime JSON parser. It uses synthetic API responses, not provider servers. The curl transport is compiled and tested for local rejection of invalid input; an actual TLS handshake and provider account compatibility still need owner-controlled validation.

Outbound prompts containing the exact session credential are rejected before reaching transport. The provider also rejects obvious raw and decoded response/catalog credential echoes. This does not substitute for the editor disclosure gate or careful user choice of project data.
