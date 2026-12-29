# Live TriForge local MCP bridge
Exp_studio TriForge, Windows live-editor integration. This is separate from the isolated triforge_mcp process. The proxy uses its stdio JSON-RPC protocol to call the actual GUI Document through one local Win32 named pipe. It shares the 154 registered document operations rather than duplicating scene code.

## Use the Windows integration

The Windows target includes the local panel and a separate `triforge_mcp_live.exe` proxy. Build the project from the root as described in the main README.

The panel begins hidden and disabled. Click AI / MCP on the Windows editor toolbar, then click Enable local MCP, and copy the displayed endpoint. Select a permission mode from the same panel. Closing the panel disables the pipe. Ask is default. Full Power requires a local user confirmation. To configure a trusted local MCP client, JSON-escape the copied endpoint. For example (replace the example pipe identifier and exe path):

    {"mcpServers":{"triforge-live":{"command":"C:/TriForge/triforge_mcp_live.exe","args":["--connect","\\\\.\\pipe\\TriForge-00000000000000000000000000000000"]}}}

Include triforge_mcp_live.exe alongside the editor when building Windows artifacts. Keep the existing triforge_mcp executable for isolated editing/testing. Native Android should reuse the portable LiveBridge or Tools registry, not Win32 IPC. The host must pump or dispatch on the actual editor owner thread and provide its own trustworthy approval UI.

## Boundaries and behavior

- No remote server listener. The Win32 transport creates a random 128-bit endpoint with FILE_FLAG_FIRST_PIPE_INSTANCE, a protected DACL granting access only to the current process user's SID, and PIPE_REJECT_REMOTE_CLIENTS. Client rejects remote/non-TriForge endpoint syntax. Same-account programs with the endpoint can still connect; local users should only share it with a trusted agent. No protection from administrators, malware running as the same user, or already trusted native plugins is claimed.
- Request size 64 KiB, response cap 1 MiB, maximum 16 queued tasks; one live call pumped per editor frame. Pending timeout cancels without late mutation. An executing call waits for its real completion (including a user dialog); closing/restarting the server cancels pending calls. If the connection breaks during an already executing call, inspect the actual project state before retrying.
- The GUI owns permission mode and approval; MCP cannot alter it. Ask uses a Win32 parent-modal confirmation of the validated action plus exact argument JSON. Auto permits normal edits and rejects destructive registered operations. Full Power allows all registered operations, still respecting the validated document, editing state, and fixed API surface. No shell, API keys, arbitrary files, plugins, networking, package installation, or update control are exposed by tools.
- Modifications are blocked while preview, inspector draft, gizmo drag, pending load or modal UI is active. Successful changes clear inspector drafts and are reflected in the existing ProjectFiles dirty comparison and Document undo history. Use the existing editor Save action to persist.
- Audit records only tool names and outcomes, bounded to 12 entries in the panel. No arguments or credentials are logged. The read-only scene export uses the registry's existing path restrictions.
- Proxy supports the legacy MCP 2025-11-25 and earlier initialize lifecycle; no modern stateless MCP or HTTP transport claim.

## Build and verification
Linux direct C++20 g++ -Wall -Wextra -Wpedantic against the actual TriForge editor document and runtime parser: portable live_bridge_tests passed, including Ask approval on the owner thread, Auto and Full Power mode checks, busy gate, actual document edits, true undo, cancellation without late execution and shutdown.

Published root CMake should include triforge_live_agent_tests on all platforms. Windows builds additionally compile triforge_mcp_live, triforge_live_agent_panel and triforge_live_pipe_tests. The latter is a no-GUI native Win32 pipe smoke using a real editor Document. Public GitHub Actions run 52604036858 verified the Windows native pipe test and editor create/undo window smoke. Interactive panel verification on a user PC remains separate.
