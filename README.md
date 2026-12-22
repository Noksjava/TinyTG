# TinyTG

TinyTG is a lightweight, Linux-native Telegram client built around TDLib. It is implemented in portable C17, uses SDL3 for its graphical frontend, and uses TDLib's C JSON interface for Telegram communication. SPGram is the proven functional and handheld design reference.

## Work areas

The project folders under `Repos/` are:

- `TinyTGX-sdl` — first priority: get the SDL application running directly, then add a windowed mode.
- `TinyTGX-tui` — terminal frontend, after the SDL direct and windowed modes work.
- `TinyTGX-de-int` — desktop-environment integration work.
- `TinyTG-arm64` — ARM64 handheld target and constrained profile.

The SDL and ARM64 work share the core and graphical frontend. The terminal frontend comes later and uses the same application behavior through a separate TUI.

## Design direction

```text
                 +----------------------+
                 |      TinyTG core     |
                 | state, commands,     |
                 | events, cache, media |
                 +----------+-----------+
                            |
              +-------------+-------------+
              |                           |
       +------+-------+            +------+-------+
       | SDL frontend |            | TUI frontend|
       | direct then  |            | later       |
       | windowed     |            |             |
       +--------------+            +-------------+
```

The graphical app must not require GNOME, KDE, or another desktop shell. Direct launch still uses Linux display facilities through SDL. Desktop integration can be added separately.

## Current status

The first SDL source now has a live TDLib adapter, phone/code/password and QR authorization flows, chat loading, message history, and text sending. The SDL application starts fullscreen; windowed mode and the terminal frontend remain later steps. Build and runtime instructions follow.

## Build and launch on Linux

Install a C17 compiler, CMake 3.21+, SDL3, SDL3_ttf, `libqrencode-dev`, and a TDLib runtime that provides the JSON interface. On Squire, the pinned TDLib 1.8.67 prebuilt is at `~/tinytg-test/tdlib/libtdjson.so`; Debian's `libtdjson1.8.38` is an older packaged alternative. Set `TDLIB_LIBRARY` to the runtime path when launching. Then build from the workspace root:

```sh
cmake -S Repos/TinyTGX-sdl/Source -B Repos/TinyTGX-sdl/Builds/linux
cmake --build Repos/TinyTGX-sdl/Builds/linux
```

Provide your own Telegram API credentials and launch the app:

```sh
export TELEGRAM_API_ID=your_numeric_api_id
export TELEGRAM_API_HASH=your_32_character_api_hash
export TDLIB_LIBRARY="$HOME/tinytg-test/tdlib/libtdjson.so"
./Repos/TinyTGX-sdl/Builds/linux/tinytg-sdl
```

`TDLIB_LIBRARY` can point to a nonstandard TDLib shared library path. `TINYTG_FONT` can point to a TrueType font when the usual Linux font paths are unavailable. TinyTG creates its TDLib database and a 0600 encryption-key file under `XDG_DATA_HOME/tinytg` or `~/.local/share/tinytg`.

On the phone-number authorization screen, click **Use QR login** or press `Q`. Scan the displayed code from Telegram on an already signed-in device under Settings > Devices. The QR is refreshed when TDLib provides a new login link.

In the SDL chat view, click a chat to open it and click **Send** to send the composer text. Keyboard controls remain available: Up/Down selects chats, Enter opens or sends, and Escape closes the conversation or exits.

For the current Squire build, launch `~/tinytg-test/run-tinytg.sh`. The launcher uses the Telegram API identity from the SPGram installer, requests QR login on startup, and selects the pinned prebuilt TDLib. Shell variables can override the app credentials if needed.

## Documentation

- [Architecture](docs/ARCHITECTURE.md) — components, threads, data flow, and dependency boundaries.
- [Roadmap](docs/ROADMAP.md) — staged implementation plan matching the repository work areas.
- [Engineering decisions](docs/DECISIONS.md) — decisions that should not silently drift during implementation.
- [SPGram reference](docs/SPGRAM_REFERENCE.md) — functional and visual behaviors to use as the reimplementation baseline.

## Upstream context

SPGram is the handheld predecessor and feature reference. It is an unofficial Telegram client for the Anbernic RG35XX series using TDLib and a Lua/LÖVE frontend. TinyTG keeps its proven interaction and feature goals while replacing the runtime and frontend with a native C architecture.

## External interfaces

- [TDLib JSON C interface](https://core.telegram.org/tdlib/docs/td__json__client_8h.html)
- [TDLib documentation](https://core.telegram.org/tdlib/docs/)
- [SDL3 documentation](https://wiki.libsdl.org/SDL3/FrontPage)
