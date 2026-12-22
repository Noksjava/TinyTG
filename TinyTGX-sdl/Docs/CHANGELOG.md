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

## 0.9.3

- Kept `getChats` list membership when transient zero-order position updates arrive during startup; archive and unarchive actions update the visible list immediately.
- Added a low-overhead window-title heartbeat with live pointer coordinates and mouse-button event count for input and event-loop diagnosis.
- Set the CMake project version to 0.9.3.

## 0.9.4

- Fitted conversation names and previews to each row and centered the empty state within the available message area.
- Sized the initial SDL window to the usable display bounds and expanded chat rows to use available height.
- Added lazy TDLib chat-photo downloads and rendered profile pictures in the conversation list.
- Labeled the self conversation as Saved Messages and replaced the pinned text badge with a drawn pin icon.
- Added global mouse polling as a fallback to SDL mouse events and kept click hit testing aligned with the rendered sidebar and row sizes.
- Added hover feedback and a compact live status footer with mouse coordinates, click count, and the exit shortcut.
- Added Ctrl+Alt+Q as an application exit shortcut.
- Made the Squire build helper retry intermittent SSH/DNS failures and restore and verify executable permissions on the launcher and app after each build.
- Set the CMake project version to 0.9.4.

## 0.9.5

- Added a keyboard and mouse Settings screen with persistent text-size, chat-row density, and reduced-motion preferences.
- Added settings pages for controls, Telegram session status, and app/runtime information, with Ctrl+, access and Ctrl+Alt+Q exit.
- Added press-versus-drag handling so mouse clicks activate on release while held movement scrolls chat lists or message history.
- Fixed pointer tracking to use SDL's window-local mouse state; global desktop coordinates were overriding motion and pinning the hover pointer at the upper-left corner on the direct SDL target.
- Routed wheel input over the chat list to chat selection and over conversation history to message scrolling, including flipped wheel direction.
- Added an SDL mouse-motion event counter to the live status line so missing backend motion can be distinguished from pointer hit-testing problems.
- Explicitly disabled relative mouse mode and window pointer grab, selected SDL's default cursor, and made the visible system cursor explicit at startup.
- Enabled SDL mouse-motion events explicitly and added an X11 global-pointer polling fallback converted into window coordinates without depending on SDL's mouse-focus state.
- Added native libinput touchpad motion for SDL's direct KMS/DRM backend. Udev discovers touchpads by capability; libinput translates their absolute sensor data into relative cursor motion. Added Linux build dependencies libinput-dev and libudev-dev.
- Removed X11 session discovery from the console test launcher.
- Removed the diagnostic footer and its mouse counters, retaining the standalone Settings button.
- Set the CMake project version to 0.9.5.

## 0.9.6

- Added the Saved Messages shortcut with a bookmark icon and support as a forwarding destination, including creating the self-chat through TDLib when necessary.
- Added an on-demand chat search field and Ctrl+F; kept the normal chat list free of a persistent search box.
- Reworked the conversation header into separate title and action rows, with responsive button sizes, archive/unarchive, pin, mark as read, and message search.
- Added latest-message times in chat rows, active-chat highlighting, bounded unread badges, and fitted labels using the actual rendering font.
- Measured message text, calculated visible rows from bubble heights, shared geometry with click handling, stabilized media preview sizes, and fitted reply and search-result text.
- Added a full-message reader opened by clicking text, with a scrollbar and wheel, arrow, Page Up/Down, Home, End, and Escape navigation.
- Tagged history and message-search requests with generations, ignoring late responses from previous chats or queries. Corrected older-page insertion order, preserved the history offset, prevented empty scroll positions and stopped older pagination at the in-memory limit.
- Corrected TDLib numeric-string parsing for 64-bit chat order values and applied zero-order list membership removals.
- Added bounded avatar retries, a 64-texture least-recently-used avatar cache, handling for immediate completed file responses, and removed duplicate image decoding.
- Added native touchpad finger-scroll events through the libinput direct backend.
- Bumped the source version to 0.9.6. Changes are queued locally for the next combined build and interactive verification.
- Compiled and deployed 0.9.6 to Squire, with executable permissions restored.

## 0.9.7

- Replaced the bottom Settings control with a top-left Misc menu containing Settings, My profile and Quit. Moved chat search beside it as an icon button.
- Styled Saved Messages and Archived Chats as consecutive navigation rows. Archive opens its own list and the same row returns to the main list.
- Converted chat-list navigation to continuous pixel scrolling, independent of selection, using the full remaining viewport. Partial rows, a clickable and draggable scrollbar, and automatic pagination indicate and expose chats below the fold.
- Removed the redundant empty-conversation status message and suppressed the expected TDLib loadChats end-of-list 404.
- Added real color emoji controls and glyph fallbacks for text using Noto Color Emoji. Installed fonts-liberation and fonts-noto-color-emoji on Squire; other Linux systems can install the equivalent packages or set TINYTG_FONT and TINYTG_EMOJI_FONT.
- Changed the default typeface to Liberation Sans with a Nimbus Sans fallback, tightened the title and chat rows, flattened the controls, added row borders and reduced unused composer spacing.
- Cached emoji icons and added a 4 MiB bounded text texture cache. Limited Telegram event processing to a short frame budget so heavy update batches cannot monopolize the UI loop.
- Adjusted the direct touchpad to use flat acceleration, disable typing suppression and edge-scroll capture, prefer two-finger scrolling where available, suppress SDL touch-to-mouse emulation, and combine motion into one cursor move per frame. Hardware behavior remains to be checked on Squire during the next build.
- Moved libinput dispatch to an independent event-driven worker with a synchronized motion and scroll accumulator. SDL cursor movement remains on the main thread; the worker no longer waits for rendering or TDLib processing before dispatching input. Removed the unconditional post-render sleep.
- Built and deployed 0.9.7 on Squire with launcher and binary executable permissions verified. Physical touchpad behavior remains to be verified.

## 0.9.8

- Added explicit keyboard focus for the sidebar toolbar, Saved Messages, Archive, chat search, chat rows, conversation header actions, messages, composer controls, reply cancellation and jump-to-latest. Added visible focus outlines using the existing layout rectangles.
- Arrow navigation selects chat and message rows, reveals focused rows automatically and fetches earlier history. Enter opens the selected chat or message actions; Escape returns through dialogs, editing and conversation states. Tab optionally cycles conversation regions.
- Added keyboard navigation to Misc, Settings, authorization, message search results and pagination, photo viewer, full-message reader and deletion confirmation. Delete confirmation defaults to Cancel.
- Added composer editing with a visible caret, UTF-8-aware left/right movement, Home/End, Backspace and Delete. Enter activates the composer, Enter while editing sends and Escape leaves editing while retaining the draft.
- Added Read message, Open media and React to the shared message actions, alongside permitted reply, forward, edit, retry, pin and deletion actions. Keyboard and mouse use the same action handlers for Saved Messages, Archive, header controls and media opening.
- Added a standalone KMS/DRM attachment browser that supports arrow selection, Enter to choose or open a folder, Left to move to the parent, Page Up/Down and Escape to cancel without requiring a desktop file dialog.
- Corrected chat-list membership using SPGram's TDLib behavior: explicit `chat_lists` overrides position-based membership, additions and removals are handled separately from ordering, last-message and draft updates replace position snapshots, and folder-only or cached chats no longer enter Main or Archive. Saved Messages appears through its dedicated navigation row only. Removed synthetic archive ordering and stale `getChats` membership overrides.
- Diagnosed the recurring cursor freeze and accidental scrolling on Squire by comparing raw touchpad reports with libinput events. A one-finger reproduction generated 54 false second-contact reports. Added a capability-based native primary-coordinate path for semi-multitouch touchpads, with continuous pointer movement for an established touch, filtering of contact-transition jumps, and two-finger scrolling only after contacts begin within 120 ms and remain stable for 200 ms. Other touchpad types retain the libinput worker.
- Built and deployed 0.9.8 on Squire. Replayed the recorded single-finger evdev trace against the new C gesture logic: 1,206 pointer-motion frames, zero accidental scroll frames. A synthetic sustained two-contact gesture produced scroll input. Physical mouse and keyboard behavior still needs verification.

## 0.9.9

- Started the SDL visual redesign from the supplied 2.0 Grey mockup, using a grey canvas, white panels, black borders and orange selection and outgoing-message color.
- Replaced padded conversation cards with a continuous scrollable numbered list, ruled separators, square profile photos, compact unread badges and a visible list count.
- Reorganized the sidebar around an always-visible chat search field, the dedicated Saved Messages and Archived Chats rows, and the conversation list. Saved Messages remains excluded from the conversation rows.
- Changed the active conversation header to show the chat photo and title in a compact top strip, with text-labeled actions and square message surfaces.
- Replaced emoji control glyphs with text and drawn marks in the sidebar, message header, composer, settings and file picker.
- Bumped the semantic source version to 0.9.9. Changes are queued locally for the next build and visual review.
- Rebuilt the chat view to match the 2.0 Grey mockup. The screen now has a white status bar with version and connection state, striped window title bars with close boxes, a chats window and a conversation window, and a footer hint bar that changes with the focused pane.
- Added an embedded 5×7 pixel font for labels, title bars, badges, buttons and hints, with a fallback to the UI font for glyphs it lacks. Body text prefers bundled Space Grotesk, then DejaVu, Liberation, Nimbus or FreeSans, with light hinting.
- Fixed oversized color emoji. Noto's fixed-size bitmaps are now scaled to the text line height and cached, and emoji clusters (ZWJ, skin tones, flags, variation selectors) are drawn inline in message text, previews and reactions.
- Message bubbles now size to their text, carry hard shadows, and draw the focused message in black with an orange marker. Photos render as small titled window cards with size and resolution, voice notes show a play button and a decoded waveform, and documents show name and size.
- Added message details, copy text and number shortcuts to the context menu, which now opens at the cursor. Added a details window and a 1–3 shortcut misc menu.
- Replaced duplicated mouse geometry with per-frame hit regions shared by all screens, and moved layout to a single per-frame computation that scales from 640×480 to wide desktop windows.
- Fixed chat names and previews losing their last character when they fit exactly.
- Added a demo and screenshot mode (`TINYTG_DEMO`, `TINYTG_DEMO_STATE`, `TINYTG_WINDOW_SIZE`, `TINYTG_SCREENSHOT`) for visual checks without a Telegram account.
- Built cleanly on Squire with no warnings, checked every demo state at 1024×600, 1280×800 and 640×480, and passed the headless TDLib startup check.
- Bundled Space Grotesk Regular, Medium and Bold (SIL OFL 1.1, licence in `Source/fonts/OFL.txt`) from the upstream floriankarsten/space-grotesk repository. The build copies `Source/fonts` next to the binary, so TinyTG picks up Space Grotesk Medium for body text and Bold for headings without system fonts. Rebuilt on Squire, checked the demo screens at 1024×600 and 640×480, and passed the headless TDLib startup check.
- Split the 6,000-line `main.c` into modules without changing behavior. `app.h` holds the shared types and palette. Each module has its own header and exports only what other modules call. The modules are `state` (chats, users, messages, drafts, settings), `updates` (TDLib update handling), `requests` (TDLib requests, media sending, message search), `text` (fonts, text cache, rich text, emoji), `ui` (drawing primitives, windows, buttons, icons), `layout` (screen and message geometry, scrolling), `view_chats`, `view_messages`, `view_overlays`, `view_settings`, `view_auth`, `file_picker`, `actions`, `input` and `demo`, with `main.c` keeping start-up, the frame render and the event loop. The build has no warnings, and every demo screen at 1024×600, 640×480 and 1280×800 matches the pre-split binary pixel for pixel apart from the clock and the persisted draft.
- Demo mode no longer reads or writes the real drafts and settings files, so demo runs leave the Telegram profile untouched and repeat screenshots are identical.
- Added a `media` module that owns every image texture and TDLib download. Chat avatars, sender avatars, photo cards and the viewer share one least-recently-used texture cache with a memory budget (48 MB by default, `TINYTG_MEDIA_CACHE_MB` from 8 to 512). Images are downscaled on decode to what they are shown at: 96 px for avatars, 640 px for cards, full size only in the viewer. In a 150-photo scroll test the cache peaked at 7.0 MB with an 8 MB budget and 46.9 MB with a 48 MB budget.
- Downloads start only for avatars and cards on screen, at most four background downloads at a time. A download is cancelled once its item has been off screen for about 1.5 seconds; downloads the user asked for are never cancelled. Failed or stalled downloads (30 seconds with no progress) retry after 2, 8 and 30 seconds, then show a failed state that the user can retry.
- Photo cards now use a medium-sized photo of at least 480 px instead of downloading the largest size. Card size comes from the photo's metadata, so rows no longer change size when an image arrives. Cards show a loading percentage and progress bar, or "LOAD FAILED · OPEN TO RETRY". Attachment rows show progress and a retry state.
- Group chats now show each sender's profile picture, or initials, next to the last message in a run of messages from the same person.
- Replaced the photo overlay with a viewer window. It shows a preview first, then the full-size image when it arrives. Zoom from fit to 8× with the wheel (centred on the pointer), double-click, the toolbar or `+`/`-`. Pan by dragging or with the arrow keys. `0` fits the image again, `R` retries a failed full-size download, and Esc, Enter, Backspace or the close box closes the viewer.
- Added demo states `viewer`, `viewer-zoom` and `stress` (a cache-budget scroll test that logs peak texture memory and RSS).
- Reworked keyboard navigation into a strict handheld model. Arrow keys move only inside the current area: the chat list is one vertical list (search and settings, Saved Messages, Archived Chats, chats), and inside a chat Up/Down move through chat bar, messages and composer while Left/Right only choose buttons in a row. Left and Right no longer jump between the list and the open chat, and Tab no longer switches panes; inside a chat it cycles chat bar, messages and composer. Enter goes one level in, opening a chat moves the focus into it, and Escape goes one level out, cancelling a reply, edit or forward before leaving the chat and returning to that chat's row. Overlays close only with Escape or Enter, no longer with Left. Inside a chat, `/` and Ctrl+F search the chat instead of jumping to chat search. The footer hints follow the current area, and `Docs/KEYBOARD.md` describes the new model.
- Added `TINYTG_DEMO_KEYS` to demo mode. It replays a comma-separated key sequence at start-up and logs the focus after each key, for repeatable navigation checks.
- Moved the Squire build scripts and the planning and keyboard documents out of the repository, into the project's `builds/sdl` and `docs/sdl` folders.
- Split the build into a `tinytg-core` library and the `tinytg-sdl` program, and added `TINYTG_TESTS`, which builds `tinytg-tests`: logic tests for chat ordering and list membership, Saved Messages, stale history pages, unread anchors, newer-page loading, reading positions, download states and retries, and the texture budget.
- Added `TINYTG_DEMO_TIME`, which fixes the demo clock so that screenshots repeat exactly.
- Fixed a chat that TDLib removes from a list (position order 0) staying in that list once its list membership had been reported explicitly.
- Chats with unread messages now open at the first unread message, under a NEW MESSAGES divider that stays in place while you read. Moving through messages with the keyboard marks them read.
- Each chat remembers where you stopped reading, and reopens there. Chats read to the end open at the newest message as before. Positions are kept for 256 chats in `positions.dat`.
- After opening at an older position or jumping to a search result, newer messages load as you move or scroll down, and End or the LATEST button reloads the newest page. New messages that arrive while you read older ones no longer get appended after a gap; sending a message returns to the newest page.
- Added demo state `unread`.
- Added GO TO QUOTED to the message menu, and clicking a reply quote does the same. If the quoted message isn't loaded, the history around it loads first. Escape returns to where you were before the jump, up to eight jumps back, before it leaves the chat; the footer shows ESC BACK while there is somewhere to return to.
- Forwarded messages show a FWD line with the original sender, chat or hidden name.
- Outgoing messages show a second tick once the other side has read them (`updateChatReadOutbox`).
- Service messages (joins, leaves, members added or removed, title and photo changes, pins, group creation, calls, auto-delete changes, screenshots, theme changes, topics, video chats) are shown as centred lines instead of "[message]", and chat previews use the same wording. Polls, locations, venues, contacts, dice, games and expired media get readable summaries.
- History requests now time out after 8 seconds, are sent once more, and then show COULDN'T LOAD MESSAGES with a retry (Enter, click, or Up for older pages). TDLib errors for a history request show the same retry instead of a status line.
- Message text now shows Telegram formatting: bold, italic (also used for quotes), code and pre blocks in DejaVu Sans Mono on a grey background, underline, strikethrough and spoilers, which stay hidden until SHOW SPOILER in the message menu. The same formatting appears in the full-text reader. `TINYTG_FONT_MONO` overrides the code font.
- Links, @mentions, mentions of people without a username and e-mail addresses are underlined and clickable, in messages and in the reader. The message menu gains OPEN LINK, or LINKS… which lists every link when there are several. @usernames and t.me links open the chat inside TinyTG, message links open the chat at that message (or jump to it, with Escape to come back), and invite links open the chat if you're already a member; otherwise the first open asks you to open the link again to join. Other links open in the system browser, or the status line shows the address when there is none.
- Fixed captions on photos, videos, GIFs, files, audio and voice notes never being shown: TinyTG looked for the caption in the wrong place in TDLib's message content.
- Photo and video albums are shown as one card with a square-cropped grid of up to ten items and the album's caption. Arrow keys treat the album as one message, clicking a tile opens that item, and the photo viewer steps through the album with Page Up/Down, `,`/`.`, `[`/`]` or the ◀ ▶ toolbar buttons, showing the position.
- Added demo states `album` and `viewer-album`.
- Added a chat menu, opened with M, the Menu key, a right-click on a chat row or the new `…` button in the chat bar: Open, Mark as read, Mute/Unmute, Pin/Unpin, Archive/Unarchive, and Delete chat / Leave group / Leave channel behind a confirmation. Pinning works in the list being shown, including the archive and folders.
- Muted chats have a grey unread badge and no longer count towards the NEW total. Muting follows Telegram's per-type defaults when a chat has no setting of its own.
- Telegram chat folders appear as a row of tabs under Archived Chats. Left/Right switch folder when the tabs are focused; a click works too. The window title shows the folder's name.
- Chat search now also finds public chats and messages across all your chats. Your own chats are filtered immediately; after a short pause, public chats (tagged PUBLIC) and matching messages (tagged MESSAGE) are listed below them. Opening a message result opens its chat at that message.
- Added demo states `folders` and `search-global`.
- Added profiles, opened with CHAT INFO in the chat menu or MY PROFILE in the settings-button menu. People show name, username, phone, last seen and bio, with Mute and Block; groups and channels show username, member count and description, with Mute and Leave. Every profile counts the chat's shared photos and videos, files, links and voice notes.
- Your own profile can change your name and bio, and has Sign out.
- Signing out asks first, then logs out of Telegram, removes this computer's drafts and reading positions, and returns to the sign-in screen without restarting TinyTG.
- New messages in other chats pop up as notifications in the top right: up to three, grouped per chat with a count, for six seconds. Muted chats, the open chat and Saved Messages never notify. Clicking one opens the chat. An optional short tone can be turned on in Settings → Notifications.
- Settings has new pages: Notifications (pop-ups, sound) and Storage and diagnostics (media cache limit 32–256 MB, cache in use, chats loaded, connection, TDLib version). Telegram account now has My profile and Sign out. These settings are saved.
- Message details show when your message was read in private chats, or how many members have seen it in small groups.
- Conversations now scroll smoothly pixel by pixel instead of jumping a whole message at a time. The mouse wheel and the arrow keys glide to their target, a touchpad or mouse drag follows the finger and coasts briefly after you let go, and LATEST glides back down. The chat list scrolls smoothly too. Setting Motion effects to Reduced makes all of it instant.
- Quitting on the Linux console no longer starts TinyTG again. The keys pressed inside TinyTG used to pile up in the console and replay into the shell, recalling the launch command; TinyTG now switches the console keyboard off while it runs and discards anything left over when it exits or crashes.
- New picker for emoji, stickers and GIFs, opened with the 🙂 button next to IMG or Ctrl+E. Emoji has nine categories plus your recent ones, remembered between runs, and inserts into the message you're typing. Stickers shows recent stickers and your installed packs and sends with one press. GIFs shows your saved GIFs and searches through Telegram's @gif bot. Stickers and GIFs show still previews for now. It works with arrows, Tab, Enter and Escape as well as the mouse, and a sticker or GIF sent while replying goes as the reply.
- t.me/addstickers links open that pack in the picker, where you can send from it or add it to your packs.
- The other person now sees "typing…" while you write a message, and it stops when you send or leave the chat.
- Voice notes and audio files now play inside TinyTG. Enter or a click plays and pauses, the waveform fills in as it plays, Left/Right on the playing message jump 5 seconds, and Space pauses or resumes. A bar at the top of the chat shows what's playing with a seek bar and a stop button, and a voice note plays on into the next one.
- GIFs and animated stickers (TGS and WebM) move in the chat, up to three at a time to spare the CPU. With Motion effects set to Reduced they stay on their first frame. Stickers are drawn on their own without a bubble, and Enter on a sticker opens its pack in the picker.
- Videos, video messages and GIFs open in a player with play/pause, a seek bar, 5-second jumps and sound. Videos are decoded at up to 640 pixels so they stay smooth on older machines.
- Building now needs FFmpeg's libraries (libavformat, libavcodec, libswscale, libswresample, libavutil), rlottie and zlib.
- Channel posts with comments show a comment count underneath. Opening it shows the discussion with the post at the top, and replies typed there go into that discussion. Escape goes back to the post.
- Forum groups open on their list of topics, with unread counts, pinned topics and closed topics marked. Enter opens a topic, messages sent there stay in it, and Escape goes back to the list. A half-written message is kept per topic until TinyTG closes.
- Group admins get MODERATE… in the message menu: mute the sender for an hour, lift restrictions, unban, remove from the group, ban, or delete all their messages. Remove, ban and delete ask first. In basic groups only removing is offered.
- In channels, posts no longer repeat the channel's own name above every message.
- Text in other alphabets no longer shows as boxes. When the main font lacks a letter, TinyTG now uses fonts installed on the system (DejaVu Sans, and Noto fonts if present) for Cyrillic, Greek, Arabic, Hebrew, Georgian, Vietnamese and more. Arabic and Hebrew are joined and run right to left. Japanese, Chinese and Korean need a CJK font such as Noto CJK installed. Extra fonts can be added with TINYTG_FALLBACK_FONTS (paths separated by colons).
- Avatar initials work in any alphabet instead of showing "#".
- Fixed stickers, GIFs, photos and files failing to send ("input file is not specified"). TDLib 1.8.67 expects the file inside a nested `inputSticker`, `inputAnimation`, `inputPhoto` or `inputDocument`. Not yet confirmed on a real account.
- Fixed Reply, Forward, Edit, Pin and Delete missing from the message menu. TinyTG now asks TDLib for each message's permissions when the menu opens.
- Fixed chats opening empty or half filled: TDLib often answers the first history request with few or no messages, so TinyTG asks again until the screen is full or the history ends.
- Reply quotes show the quoted sender and text, or what kind of media it was, instead of "[message]". A quote from another chat opens that chat.
- TinyTG is now compiled with optimisation. Builds without an explicit build type used to have none.
- Long names are no longer cut in the middle of a character, and TinyTG ends itself if shutting down takes longer than 20 seconds.
- Screen checks draw without OpenGL and share one start-up (`TINYTG_CASES`), with one screen still checked through OpenGL. The whole suite takes about a minute on Squire instead of five and a half.
- New Performance page in Settings: a preset (Auto, Low, Balanced, High), video quality, hardware decoding, decoder shortcuts, dropping late frames, decoder threads, animated items at once, audio buffer, audio output and memory cache. Auto times a short decoding test once, at the first start, and picks a preset; Measure this computer repeats it. Changing any value makes the preset Custom.
- Videos use Telegram's own smaller H.264 copies when the chosen quality is below the original. Frames go to the graphics card as YUV instead of being converted on the CPU. When the picture falls behind the sound, late frames are skipped. VA-API and VDPAU are tried once and TinyTG goes back to software decoding on any error. Hardware decoding has not been seen working on real hardware yet, only falling back.
- Sound goes straight to ALSA when neither PipeWire nor PulseAudio is running, which removes PipeWire's error lines at start-up.
- Videos show the tiny preview from the message at once, then the thumbnail, or a saved first frame when Telegram sent no usable thumbnail. Every video and video message shows its length on the picture.
- Downloaded files now have a disk limit: 512 MB by default, from 256 MB to 20 GB, any typed amount, or no limit. Above it TinyTG removes the least recently used files down to 90%. It never touches the open chat or files opened in the last hour. Files can also be removed after 1 week, 1 month or 3 months unopened. Settings → Storage shows usage by type and clears each type or everything, after a second press.
- Settings pages scroll when they don't fit. Notification sound is on by default, including for existing settings files.
- Bundled IBM Plex Sans Medium and Bold for Cyrillic, Greek, Arabic, Hebrew, Devanagari and Thai (SIL OFL 1.1, licence in `Source/fonts/OFL-IBMPlex.txt`), used before system fonts. Chinese, Japanese and Korean still need Noto CJK installed.
- The photo viewer and the video player have an × in the corner, a control bar, and fullscreen without a window frame (F; F or Escape returns). In fullscreen and during playback the controls disappear after three seconds without the mouse or a key.
- The video player has volume (Up/Down, wheel or slider), mute (M) and a seek bar that can be dragged. Clicking the picture plays or pauses. The volume is remembered.
- The photo viewer can rotate (R) and show the actual size (1), and has arrows at the sides for albums.
- Both can save the file (S) and open it in another program (O). Settings → Storage chooses the folder for saved files; existing files are never overwritten.
- Popups moved to the bottom right and got bigger: picture or initials, sender and chat, two lines of text, a bar showing how long they stay, and an × to close. A click (or F2 for the newest, Shift+F2 to dismiss) opens the chat at that message.
- Popups for chat events: mentions (also in muted chats), reactions to your messages, pinned messages, calls, new chats and being added to a group. Settings → Notifications switches each one. TinyTG can't answer calls; the popup only announces them.
- Errors are popups with a red edge instead of text in the status line, with RETRY for sending, downloads and loading history. The same error again raises a count.
- The sticker and GIF picker shows moving previews, as many at once as Settings → Performance allows, always including the selected one. GIFs fill their cell. The picker grows with the window: more columns when wide, fewer and bigger cells on small screens.
- Settings → Chats → "Preview stickers and GIFs before sending" (off by default) shows the chosen item large with SEND and CANCEL.
- GIFs in the chat have no window frame, title or size line, only the time; a caption or reply goes into a bubble underneath. Photo and video cards lost their size line too. DETAILS in the message menu now lists file name, size, dimensions and length.
- FORWARD opens a window: type to search, Saved Messages first, then recent chats, Space ticks up to 20 chats. It can hide the sender's name or the captions (hiding captions also hides the sender; Telegram allows only that) and send a comment along. A popup says where it went; failures name the chat.
- S on a message (or SELECT in its menu) starts selecting messages; Space or a click ticks them and Enter forwards them, up to 100. Albums go as a whole.
- "FWD · name" is a link when Telegram says where the original is, also as OPEN ORIGINAL in the message menu.
- Short animations, in steps to suit the pixel look: windows and menus grow into place and fold up when closed, new messages slide in, your own pop from the composer, deleted ones shrink away, reactions bounce (yours with a burst), unread badges and the NEW button bounce, highlights glide between rows, popups slide in and out, and buttons rise under the pointer and press in.
- Three pixel dots beside the chat title show that someone is typing.
- Loading places show a pixel spinner. With reduced motion the LOADING text stays.
- Settings → Performance → Interface animations: None, Fewer or All. The Low preset uses Fewer. Settings → Visual → Motion effects → Reduced turns all of them off.
- New disk limits apply when you leave the Storage page, not while you step through the values, and the row says how much would be deleted.
- Saving a video always takes the original, downloading it first if a smaller copy is playing. Quitting waits for a copy that is being written.
- F1 no longer opens Settings on top of another open window, where keys still went to the window underneath.
- Before forwarding, TinyTG asks Telegram whether each message may leave the chat, so a comment never goes out on its own. The bar shows FORWARD and CANCEL while you select messages.
