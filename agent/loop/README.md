# TriForge bounded remote editor agent loop

The core reuses the actual C++ editor Document and Tools registry, plus the BYOK provider Session. The policy enforced by the Tools registry is not bypassed. Tests execute genuine scene edits and undo; network responses are mocked and no provider API keys are used.

## Entry point

The owner must explicitly enable the remote agent, select a provider/model/effort and tools, and acknowledge that prompts and approved scene information are sent to their chosen provider, potentially incurring charges. The trusted editor host constructs `AgentRun(Tools&, RunOptions, userGoal, DisclosureGate)` on its owner/UI thread. This is intentionally a state machine, not a blocking networking call.

1. Choose `RunOptions.allowedTools` from the real `Tools::list()` catalog. Set `userEnabled=true` only from a local user's explicit opt-in. Open the provider settings and refresh models with the separately held Session. The owner chooses a discovered model and exact supported effort; neither the model nor project script can change these options.
2. On the owner thread call `nextModelRequest()`. No request is returned unless enabled, ready, within budgets and the disclosure gate permits the entire outgoing payload. Copy/move the returned ModelRequest to a serialized background provider worker.
3. On the worker, call `requestModel(session, transport, request)`. The provider Session remains on the worker; no key is in the ModelRequest, model prompt or tool arguments. This helper calls the provider's actual one-turn API; the trusted transport is chosen by the host.
4. Post the ticket and TextResult back to the editor owner thread. On that thread call `acceptModelReply(ticket, result)`. It validates the strict envelope, tool allowlist, disclosure gate and then runs `Tools::call`, which independently checks mode, schema, user approval and editor validators. The host can mark its existing project dirty if `successfulEdits()` increases. The host should also show genuine operation counts and normal editor undo history separately from untrusted model final text.
5. Repeat only while state is Ready. Finished exposes final local message; Blocked, Failed, Cancelled, or BudgetExhausted ends the run without retries. The owner can cancel waiting turns immediately; stale or duplicate replies are ignored. No automatic retries or unscheduled secondary actions.

The worker helper supports the existing provider module's Responses API, Gemini Interactions API, Claude Messages API and Groq or compatible Chat Completions **text responses**. Tool calls are an application-level JSON envelope, not vendor-native function calling. The provider can fail to follow instructions: invalid or incomplete outputs end the run instead of guessed recovery. Native provider-specific tool call schemas, thought-signature replay, streaming, and tool-choice features are not implemented. This distinction must be reflected in the mobile UI.

## Data boundary

Two strictly validated responses are accepted: `{"kind":"call","tool":"scene_summary","arguments":{}}` or `{"kind":"final","text":"Done"}`. Unknown fields, markdown fences, non-JSON number grammar, trailing text, duplicate keys (including nested), malformed UTF-8 and Unicode surrogate escapes are rejected. The runtime parser does not preserve surrogate pairs, so model replies must use actual UTF-8 for supplementary characters.

A model has no authority to enable itself, change permission mode, register more tools or claim approval. Actual permission callbacks live in the Tools registry. Ask mode uses trusted per-edit approval; Auto blocks destructive edits; Full Power is still bounded to the registry and its validators. This loop further limits access to owner-selected tools and refuses the bulk `scene_export` operation. Tool responses are quoted data and marked untrusted in subsequent prompts. An invalid or denied tool ends the run; it is not retried. A model's final text is not proof of edits.

The mandatory trusted `DisclosureGate` sees the user goal, entire outgoing prompt, canonical tool arguments, tool results and final local answer in separate categories. The host must enforce its own sensitive-project disclosure policy (including rejecting contact details, owner keys and other secrets), never log inputs, and deny when uncertain; a generic scanner cannot identify all arbitrary secrets. Do not expose keys through agent tools or settings access. The model has no access to the key held by provider Session; even if a private token was mistakenly placed in a scene name, the host gate must withhold it before network transmission. Choose a minimal tool allowlist and avoid broad scene reads when unnecessary. A callback returning true unconditionally is not a suitable production configuration.

The run bounds steps (1–16 calls, 0–15 tool operations), per-request and aggregate requested output tokens (max 32,768), prompt bytes (max 96 KiB), replies (32 KiB), tool-result bytes (max 16 KiB), and JSON nesting. There is only one outstanding model ticket per run. Distinct runs get different tickets. Only the owner thread can dispatch or mutate. Cancelled waiting requests can still complete on the wire and may incur charges, but their results cannot execute tools. Cancellation during a synchronous editor operation stops subsequent work, not an already committed edit; host approval callbacks must reject when cancellation occurs. Completed edits stay in the document and its normal undo stack. No automatic rollback or hidden deletion. Provider worker and UI must coordinate lifetime; never destroy the Run or Session while a method on that same object is executing.

## Build and verification

With sibling `agent/tools`, `agent/providers`, `editor` and `runtime` source:

`cmake -S . -B build && cmake --build build && ctest --test-dir build --output-on-failure`

Linux g++ compiled the module using C++20 with warnings treated as errors, linking actual Editor Document, component validation, Tools registry and provider API core. Test runs one provider-wire mock workflow across worker and owner threads: inspect, create cube, set position, inspect, complete, then verify actual document and undo. Additional tests cover malformed envelopes, injected approval, forbidden names, policy veto, mode boundaries, stale replies, budget exhaustion and synthetic credential leakage. No live endpoint calls, Android device UI, Windows GUI, or production-agent experience verified.
