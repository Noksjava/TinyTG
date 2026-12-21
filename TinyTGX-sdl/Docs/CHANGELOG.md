# TinyTG SDL changelog

## 0.1.0

- Added QR-code authentication through TDLib's `requestQrCodeAuthentication` flow.
- Rendered the current `tg://` login link as an SDL QR code and refresh it when TDLib rotates the link.
- Kept phone-number, login-code, and password authentication available; the QR button or `Q` requests QR login from the phone-number state.
- Added `libqrencode` as an SDL build dependency.
- Built the SDL app on Squire against Debian's `libqrencode` package.
- Removed Squire's abandoned TDLib source checkout and partial build; restored the matching prebuilt TDLib 1.8.67 runtime after verifying its published SHA-256.
- Installed SPGram's app credential pair from its checksum-verified 0.2.76 release into a mode-0600 Squire-only file; the launcher reads it without exposing values or adding them to source.
- Ran the publisher's offline verifier: the binary reports TDLib 1.8.67 and commit `42e6a5259551178d1dab54a22ad96d14bd906e20`, and passes a JSON API smoke request.
- Confirmed TinyTG stays running in a headless startup check with the matching prebuilt TDLib 1.8.67 runtime; Debian's packaged TDLib 1.8.38 was also smoke-checked.
- Added mouse hit targets for authentication, QR login, chat selection, and message sending; kept keyboard controls and made the Squire build helper verify the prebuilt is present before building.
- Removed gamepad handling from the desktop SDL target; the handheld target remains separate.
- Added a Squire launcher that uses SPGram's bundled app identity by default, allows shell overrides, selects the pinned TDLib path, and requests QR login on startup.
- Confirmed the launcher initializes and stays running with the local app identity and automatic QR mode in an eight-second headless check.
- Rebuilt and synced successfully on Squire; the helper's automatic headless app and TDLib load check passed.
- Updated the Squire launcher to find the existing `/home/squire/tinytg-test` installation when launched from the root console session, and to use the resolved install path for credentials, TDLib, and the app binary.

## 0.2.0

- Replaced forced fullscreen startup with a resizable 1280×800 desktop window.
- Reworked the chat layout with a conversation sidebar, header, message canvas, avatar initials, unread badges, and a larger composer.
- Added live chat filtering by title and last-message preview.
- Added wrapped message text and responsive sidebar, bubble, and list sizing.
- Connected chat unread-count updates to the visible badges.
- Built and synced the SDL app on Squire; the headless TDLib startup check passed.

## 0.3.0

- Added SDL_image decoding for Telegram photo messages and requested the largest available photo size from TDLib.
- Started photo downloads through TDLib and replaced download placeholders when `updateFile` reports a completed local file.
- Added older-message pagination with mouse-wheel and Page Up/Page Down navigation, preserving the visible history position as older pages arrive.
- Increased the in-memory message window to 400 entries and release loaded textures when messages are replaced or the app closes.
- Added SDL3_image as an SDL build dependency on Squire.
- Made photo downloads lazy so only visible photos are fetched as the user moves through history.

## 0.4.0

- Added lazy loading of additional main-list chats through TDLib's `loadChats` as the sidebar selection reaches the end of loaded conversations.
- Marked the newest message viewed when a conversation opens and new incoming messages arrive while the user is at the latest messages.
- Applied TDLib inbox-read updates to unread badges.
- Added local-time timestamps to message bubbles.

## 0.5.0

- Resolved sender user IDs to profile names through TDLib `getUser` and refreshed existing message labels when profile data arrives.
- Resolved group and channel sender IDs to loaded chat titles.
- Added lazy thumbnail loading for video, animation, sticker, document, and video-note messages when TDLib provides a thumbnail file.
- Kept media captions and message-type labels alongside rendered thumbnails.
- Built and synced the SDL app to Squire; the headless TDLib startup check passed.

## 0.6.0

- Added message reaction counts and chosen-state badges from TDLib message interaction updates.
- Added a React button to toggle a thumbs-up reaction through TDLib.

## 0.7.0

- Switched mouse hit testing to SDL3 renderer coordinate conversion for high-DPI and scaled-window accuracy.
- Explicitly enabled the SDL mouse cursor during window startup.
- Added message search within the active chat, paginated result browsing, and click-to-jump with nearby history context.

## 0.8.0

- Added message reply actions, reply previews in the composer and message bubbles, and reply-aware text sending through TDLib.
- Preserved the typed composer draft while selecting a reply target and added Escape and Cancel to clear reply mode.

## 0.9.0

- Reworked the SDL theme with clearer typography, rounded chat rows, avatars, message bubbles, reaction chips, and composer surfaces.
- Added edit and revoke-delete controls for outgoing messages, with Escape to cancel an edit.
- Set the CMake and TDLib application version to semantic version 0.9.0.

## 0.9.1

- Added saved per-chat message drafts under SDL's per-user preferences directory.
- Added sent, sending, and failed message states with TDLib retry support and message update reconciliation.
- Added native SDL photo and file selection, outbound photo/document messages with captions, download progress, and external media opening.
- Added an in-app fit-to-window photo viewer.
- Added message action menus for reply, edit, forward, pin/unpin, retry, and confirmed deletion where TDLib permits each action.
- Added main and archive chat views, archive/unarchive and pin/unpin chat actions, and TDLib-driven chat ordering.
- Added unread-message divider and jump-to-latest interaction.

## 0.9.2

- Removed the sidebar subtitle, chat search field, and keyboard hint strip.
- Moved main and archived chat navigation into the space freed by the search field.
- Kept conversations visible from `getChats` results even when TDLib has not supplied a nonzero position yet, and seeded their displayed order from the returned chat IDs.
- Replaced mouse hit testing with window-to-render-output scaling for touchpad and high-DPI window input.
- Added a visible conversation loading and count status so an empty sidebar is distinguishable from loading.
- Set the CMake project version to 0.9.2.
- Bundled the Linux x86-64 TDLib 1.8.67 shared runtime at `Builds/tdlib/linux-x86_64/libtdjson.so`, from TDLib commit `42e6a5259551178d1dab54a22ad96d14bd906e20` (SHA-256 `e2ceb6c53a1c1b0ff2095df7c2fc5e9a7f733dba5733009b4cf12be01e1e4d32`); the Squire build helper now deploys this copy.
