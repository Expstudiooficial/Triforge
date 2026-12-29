# Mobile plugins

Open Plugins in the native Android editor to import a local UTF-8 `.tfplugin.json` manifest or install the bundled Neon Tools example. Plugins are stored privately per project, disabled initially, and reviewed by their SHA-256 fingerprint. Enable only a trusted plugin; invoking an editing command asks for explicit approval. Disable or uninstall from the same panel. Commands use the existing editor's undo, save and project session.

Use [Neon Tools](examples/neon-tools.tfplugin.json) as a starting point. The format is `triforge-mobile-plugin`, version 1, with a unique ID, name, release, description and commands. Each command has an ID, name, description, action and args. Supported actions: `spawn_primitive`, `apply_material`, `transform_delta`, `configure_light`, `configure_camera`, `configure_physics`, and `rename_entity`. See the exact argument schema in [the registry](app/src/main/cpp/mobile_plugin_registry.cpp). Unknown actions and nonconforming input are rejected. This format is deliberately declarative; it cannot execute arbitrary native code, download code, execute shell commands, or access the network. The desktop native extension interface is separate.

The portable native test `triforge_mobile_plugin_tests` exercises valid commands and invalid manifests against the real authoring document. Full Android UI testing requires an installed APK.
