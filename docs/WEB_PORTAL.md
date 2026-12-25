# Web portal design and reuse

The web portal gives a game a browser launch page, a place to manage saves, and optional links to native builds. Projects can use it with player-supplied game data and adapt the runtime integration, visual theme, and available features to their game. See [BUILDING.md](../BUILDING.md#web-portal-configuration) for build commands and the feature switch reference.

## UX and visual design

- **Make the launch path clear.** When players need to bring their own game data, offer a file picker and a drop target. Show the selected file and explain when Play is unavailable. Keep Play explicit for preloaded game data and for returning players with cached game data. Validate the selected data before starting the game.
- **Give each stage a clear job.** Loading reports runtime progress, setup requests game data, ready shows the cached selection or confirms preloaded game data, and running gives the screen to the game. The setup and ready panels share one Play control, so fullscreen preferences and event handlers carry over between them. Keep progress and errors visible near the action that caused them.
- **Put secondary tasks around the player.** The player toolbar holds resolution, sound, fullscreen, and Extra Options. Debugging and runtime settings live behind disclosure. Memory Card has separate views for local status, device sync, and ZIP backups. When phones serve as the save-sync hub, put Memory Card first on narrow screens. Give visitors clear links to play in the browser or download a native build, when available. Put applicable browser performance notices near the player. Show touch controls once the game is running.
- **Make local storage choices visible.** Explain how the portal handles game data locally, let players choose whether to cache it, and give them a way to clear the cached copy. Offer save export and import for portability, including projects that disable device sync.
- **Use the game's identity on useful surfaces.** Carry the theme through the stage frame, status display, controls, and save views. Keep text readable, focus visible, and disabled and error states clear. Use original artwork and leave room for the running game.
- **Check the same flow at both sizes.** Review file selection, startup feedback, fullscreen, and save access at desktop and phone widths. Test keyboard, touch, and gamepad paths where supported. Verify text contrast over the actual theme background, especially for helper and status text.

## How the pieces fit

| Layer | Source | Responsibility |
| --- | --- | --- |
| Page | [`web/index.html`](../web/index.html) | Shared markup, canvas, stage panels, controls, and Emscripten shell template. |
| Portal behavior | [`web/scripts/portal.js`](../web/scripts/portal.js) | Configures the global `Module`, handles input and fullscreen, manages browser save storage and ZIP transfers, and reports runtime status. |
| Media bridge | [`web/scripts/iso_bridge.js`](../web/scripts/iso_bridge.js) | File selection and stage state, optional OPFS caching, local game data validation and range reads, and the runtime start call. |
| Game integration | [`web/scripts/`](../web/scripts), [`config/controls.json`](../config/controls.json) | Save parsing and sync UI, video integration, and touch controls. Share control mappings with native ports where supported. |
| Visual layers | [`web/styles/portal.css`](../web/styles/portal.css), [`web/themes/`](../web/themes) | Base layout, responsive rules, and component defaults. The selected theme supplies the project's palette, materials, and visual details. |
| Project configuration | [`config/web-portal.json`](../config/web-portal.json), [`web/assets.json`](../web/assets.json) | Project identity, theme, feature switches, and the source-to-public URL mapping for static assets. |

The file-based data bridge reads ranges with `File.slice()` and can cache game data in OPFS. [`storage.js`](../web/scripts/storage.js) asks for persistent storage when the player presses Play, imports a ZIP, or receives a save. Emscripten IDBFS persists saves through IndexedDB at the game's configured save path. Save status and ZIP import/export can operate independently of device sync.

Load the classic portal script before Emscripten's generated script so the runtime receives the global `Module` configuration. Vite renders the template and serves live source assets alongside the built runtime. CMake resolves the same project config and asset map for static builds. Keep the cross-origin isolation service worker at the published root so its scope covers the site under a repository path. The zero-preload interpreter's `web-portal` install component stages the public asset manifest, selected theme, and HTML/JS/WASM runtime for GitHub Pages.

## Adapting the portal to another game

1. **Set project identity.** Update the game and project names, the expected game data label, and the repository URL in `web-portal.json`. Replace `donationUrl` with your own link, or leave it empty to hide the line: **as copied, it sends donations to hell2k's author.** Review the About and download sections for platform, licensing, and compatibility details.
2. **Choose the available features.** Toggle native downloads, Memory Card Sync, and the Firefox and mobile notices for the target build. The mobile notice requires native downloads. Turning off Memory Card Sync keeps local save status and ZIP backups available.
3. **Create a theme.** Set `theme` to an empty string to preview the base portal. Add a stylesheet in `web/themes/`, select it by filename stem, and set `themeColor` for browser chrome. Build on the palette variables in `portal.css`. Keep project-specific typography, materials, colors, and ornament in the theme, and shared layout and interaction states in the base stylesheet. Update the manifest for project artwork and icons.
4. **Adapt the runtime boundary.** Check the start export, canvas dimensions, game data format and validation, boot paths, OPFS key, save path and parser, sync integration, and control mappings. Adapt or replace the data bridge for the target runtime.
   - **Rename every browser storage name.** GitHub Pages sites of one owner share the same origin, so they share IndexedDB, OPFS, and `localStorage`. IDBFS names its database after the mount path: a second game that keeps `/hell2k/ms0/PSP/SAVEDATA` would share its save storage with this one. Put the project name in the mount path, the OPFS file name, and all keys, then change the prefix in `tests/test_web_storage.py`, which refuses any other name and any delete that is not limited to one name.
   - **Replace the relay address and encryption labels.** `memory_card.js` points to hell2k's game ID on the shared [relay-save-now](https://github.com/VFansss/relay-save-now) and uses `hell2k-mc-` labels. Register your own game ID there or deploy your own relay, and choose labels unique to your game, identical in the web and native clients, or turn Memory Card Sync off.
5. **Verify the published experience.** Check the first visit, cached return visit, invalid media, save import/export, and disabled features. Test the final package under its intended hosting path and confirm it contains only the runtime and allowed public assets. Keep game data and builds containing translated game code out of the public package.
