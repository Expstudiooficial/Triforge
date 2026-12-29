# Mobile scoped editor agent

This is an isolated source overlay on the native Android editor and one-turn BYOK panel. It uses the actual editor Document, Tools registry and bounded AgentRun state machine. Agent tool requests use the loop module's strict JSON envelope over text inference; they are not vendor-native function calling. No protected files, API keys or project paths are given to model tools.

## Use and build

The public Android app includes the scoped editor agent in the AI panel. Connect a provider using your own session-only API key, choose a discovered model, set its verified reasoning effort where supported, choose a permission mode and explicitly allow the desired tool groups. The agent targets the current editor document. Build with the normal Android command; no API key is needed to compile.

## What this actually enables

A user explicitly selects a provider-supplied model and supported effort, types a short goal, chooses mode and individual tool groups, and confirms destination/data/charge disclosure. The remote run admits a maximum of 26 ordinary registered scene operations (scene count, seven create operations, eight transform operations, ten numeric material operations); optionally it can read the pre-existing selected entity's ID or delete newly-created entities. It never grants arbitrary 300-tool access or global app/OS power. The native registry validates schemas and all Document operations. No arbitrary paths, code, plugin install, reparenting, bulk scene export, names of existing entities, provider credential storage, or unrestricted scene enumeration are exposed.

- **Ask:** every above-read operation invokes a trusted local modal showing exact tool and arguments; it must be approved once, else stops. Timeout, dismissal or cancellation denies.
- **Auto:** scoped edits proceed automatically, destructive operations are not admitted; the registry also rejects destructive calls.
- **Full Power:** can authorize undoable deletion of entities created during this run, without per-edit prompts. Deletion is unavailable if an existing selected entity is included (it could have unrelated descendants). Full Power still cannot leave the run-specific tool/ID scope.

The default scope allows only IDs created during that run, plus scene count if selected. An optional checkbox lets the owner expose the currently-selected entity ID and numeric transform/material properties. IDs guessed by the model are rejected. Only simple generated entity names are admitted; output validation permits numeric/boolean/ID results and a narrowly defined summary, never existing entity names or file contents. A conservative credential/contact/path marker scan rejects suspicious user goals, arguments and outbound/model text. This scan is not a universal secret detector; the provider boundary must also reject the exact key from outbound requests (the public provider core separately enforces this).

The editor worker owns the live Document and all native tool dispatch. Model requests are executed only on the separate serialized provider worker holding the BYOK key. The main UI remains responsive and intentionally disables other editor interactions during a run. At most eight provider requests of 1,024 requested output tokens and six tool calls per run; rejected commands are not retried. Cancellation stops pending tools or later steps, not an already committed edit. Each successful edit attempts existing app-private autosave; save failure stops the run and preserves the in-memory edit for explicit export. Accepted operations are normal Document undo events. Final UI reports actual local registry counts/audit separately from the untrusted model message.

## Verification

The native scope regression was compiled with the actual public v0.9 runtime JSON parser, Editor Document and validation, Tools registry, provider core and AgentRun. It passed Ask approvals, Auto scope, Full Power deletion only for new IDs, explicit selected ID scope, credential marker rejection, denied approval, cancellation/ticket rejection, and stop on autosave failure. Real Document entities/transforms/undo history—not fake tool responses—are tested. The renderer is updated through the existing mobile host after the run. Android app SDK compilation, live provider compatibility and device/UI smoke remain separate validation gates. No live credentials/API calls.

Host CMake can build the added `mobile_agent_scope_tests` target after overlay integration with the existing mobile-host instructions plus `-DTRIFORGE_LOOP_DIR="$PWD/agent/loop"`; run the produced executable directly.

A complete desktop JVM/JNI smoke also passed with synthetic provider responses: two real owner approval callbacks, actual cube creation and X transform=3, a real 240×180 renderer frame, and the same persisted ID/transform restored from disk. See `tests/MobileAgentJniSmoke.java`. No live service or physical Android-device test was used.
