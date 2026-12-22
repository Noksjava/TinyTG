#ifndef TINYTG_APP_H
#define TINYTG_APP_H

#include <SDL3/SDL.h>
#include <SDL3_image/SDL_image.h>
#include <SDL3_ttf/SDL_ttf.h>
#include <qrencode.h>

#include "performance.h"
#include "json.h"
#include "pixel_font.h"
#include "td_client.h"
#ifdef TINYTG_DIRECT_INPUT
#include "direct_input.h"
#endif

#include <stdbool.h>
#include <ctype.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#ifndef TINYTG_VERSION
#define TINYTG_VERSION "0.9.9"
#endif

enum {
    MAX_CHATS = 1000,
    MAX_MESSAGES = 400,
    MAX_FALLBACK_FONTS = 160,
    MAX_READING_POSITIONS = 256,
    MAX_SEARCH_RESULTS = 50,
    TEXT_CAPACITY = 4096,
    AUTH_FIELD_Y = 144,
    AUTH_FIELD_HEIGHT = 56,
    AUTH_CONTINUE_Y = 218,
    AUTH_CONTINUE_HEIGHT = 42,
    AUTH_QR_Y = 276,
    AUTH_QR_HEIGHT = 46,
    CHAT_LIST_Y = 180,
    CHAT_ROW_HEIGHT = 66,
    CHAT_COMPOSER_HEIGHT = 50,
    CHAT_SEND_WIDTH = 86,
    TEXT_CACHE_SLOTS = 256,
    MEDIA_SLOTS = 192,
    DOWNLOAD_SLOTS = 384,
    MAX_HITS = 512
};

typedef struct Box {
    float x;
    float y;
    float w;
    float h;
} Box;

typedef enum MotionKind {
    MOTION_ARRIVE,
    MOTION_REACTION,
    MOTION_BURST,
    MOTION_BADGE,
    MOTION_NUDGE,
    MOTION_SEND,
    MOTION_KINDS
} MotionKind;

typedef enum MotionSlide {
    SLIDE_CHATS,
    SLIDE_MESSAGE_MENU,
    SLIDE_CHAT_MENU,
    SLIDE_MISC_MENU,
    SLIDE_SETTINGS,
    SLIDE_FORWARD,
    SLIDE_COUNT
} MotionSlide;

typedef enum MotionWindowId {
    WINDOW_PICKER,
    WINDOW_SEARCH,
    WINDOW_DETAILS,
    WINDOW_MESSAGE_MENU,
    WINDOW_DELETE,
    WINDOW_FORWARD,
    WINDOW_PROFILE,
    WINDOW_CHAT_MENU,
    WINDOW_LEAVE,
    WINDOW_MISC,
    WINDOW_READER,
    WINDOW_VIEWER,
    WINDOW_PLAYER,
    WINDOW_COUNT
} MotionWindowId;

enum { MAX_MOTION_ITEMS = 32, MAX_MOTION_GHOSTS = 4, MAX_TYPISTS = 16 };

typedef struct MotionItem {
    MotionKind kind;
    bool active;
    int64_t key;
    size_t index;
    uint64_t tick;
    float x; /* where it was last drawn */
    float y;
} MotionItem;

/* The space a deleted message leaves, closing up. */
typedef struct MotionGhost {
    int64_t below_id; /* the message under it; 0 at the end */
    float width;
    float height;
    bool outgoing;
    uint64_t tick;
} MotionGhost;

typedef struct MotionSlideState {
    int key;
    float from;
    float to;
    uint64_t tick;
    unsigned frame;
} MotionSlideState;

typedef struct MotionWindow {
    bool open;
    bool closing;
    uint64_t tick;
    Box box;
} MotionWindow;

typedef struct Typist {
    int64_t chat_id;
    int64_t sender_id;
    uint64_t tick;
} Typist;

enum { MAX_FORWARD_MESSAGES = 100, MAX_FORWARD_CHATS = 20 };

enum { MAX_FOLDERS = 10, MAX_SEARCH_EXTRA = 20 };

typedef struct ChatFolderPosition {
    int id;
    int64_t order;
    bool pinned;
} ChatFolderPosition;

typedef struct Chat {
    int64_t id;
    int64_t last_read_inbox_message_id;
    int64_t last_read_outbox_message_id;
    int64_t last_message_id;
    int64_t last_message_date;
    int64_t main_order;
    int64_t archive_order;
    int64_t private_user_id;
    int photo_file_id;
    char title[192];
    char preview[256];
    char draft[TEXT_CAPACITY];
    int unread_count;
    bool main_pinned;
    bool archive_pinned;
    bool main_member;
    bool archive_member;
    bool membership_explicit;
    bool membership_known;
    bool is_group;
    bool is_channel;
    bool mute_default;
    int mute_for;
    int64_t supergroup_id;
    int64_t basic_group_id;
    ChatFolderPosition folders[MAX_FOLDERS];
    size_t folder_count;
} Chat;

enum { PROFILE_MEDIA_KINDS = 4, MAX_TOASTS = 3 };

enum { MAX_GROUPS = 1000, MAX_TOPICS = 200, MAX_THREAD_DRAFTS = 16 };

typedef enum ThreadKind {
    THREAD_NONE,
    THREAD_COMMENTS,
    THREAD_TOPIC
} ThreadKind;

typedef struct GroupInfo {
    int64_t id;
    bool basic;
    bool is_forum;
    bool can_restrict;
    bool can_delete;
} GroupInfo;

typedef struct Topic {
    int64_t id;
    int64_t last_date;
    int unread;
    uint32_t color;
    bool pinned;
    bool closed;
    bool general;
    char name[128];
    char preview[160];
} Topic;

typedef struct ThreadDraft {
    int64_t chat_id;
    int64_t thread_id;
    ThreadKind kind;
    char text[TEXT_CAPACITY];
} ThreadDraft;

typedef struct Profile {
    int64_t chat_id;
    int64_t user_id;
    int generation;
    bool is_self;
    bool is_channel;
    bool is_bot;
    bool blocked;
    int member_count;
    int media_counts[PROFILE_MEDIA_KINDS];
    char title[192];
    char first_name[128];
    char last_name[128];
    char username[72];
    char phone[40];
    char status[96];
    char about[512];
} Profile;

typedef enum ToastKind {
    TOAST_MESSAGE,
    TOAST_EVENT,
    TOAST_ERROR,
    TOAST_INFO
} ToastKind;

typedef enum RetryKind {
    RETRY_NONE,
    RETRY_SEND,
    RETRY_DOWNLOAD,
    RETRY_HISTORY
} RetryKind;

/* Chat events that can be switched off one by one in Settings. */
enum {
    NOTIFY_MENTIONS,
    NOTIFY_REACTIONS,
    NOTIFY_PINS,
    NOTIFY_CALLS,
    NOTIFY_NEW_CHATS,
    NOTIFY_ADDED,
    NOTIFY_EVENTS,
    MAX_RETRY_IDS = 8
};

typedef struct Toast {
    ToastKind kind;
    int event;
    int64_t chat_id;
    int64_t message_id;
    int64_t sender_user_id;
    int64_t sender_chat_id;
    RetryKind retry;
    int64_t retry_ids[MAX_RETRY_IDS];
    size_t retry_count;
    int count;
    uint64_t tick;
    uint64_t lifetime;
    uint64_t shown; /* when it first appeared; tick moves when it repeats */
    char title[96];
    char sender[96];
    char text[224];
} Toast;

typedef struct ChatFolder {
    int id;
    char name[64];
} ChatFolder;

typedef struct FoundMessage {
    int64_t chat_id;
    int64_t message_id;
    char text[160];
} FoundMessage;

typedef enum ChatRowKind {
    CHAT_ROW_LOCAL,
    CHAT_ROW_PUBLIC,
    CHAT_ROW_MESSAGE
} ChatRowKind;

typedef struct ChatRow {
    ChatRowKind kind;
    int64_t chat_id;
    size_t chat_index;
    size_t found_index;
} ChatRow;

enum {
    STYLE_BOLD = 1,
    STYLE_ITALIC = 2,
    STYLE_CODE = 4,
    STYLE_UNDERLINE = 8,
    STYLE_STRIKE = 16,
    STYLE_SPOILER = 32,
    STYLE_LINK = 64,
    MAX_TEXT_SPANS = 24,
    MAX_MESSAGE_LINKS = 6,
    ACTION_LINK_BASE = 100
};

typedef struct TextSpan {
    uint16_t start;
    uint16_t end;
    uint8_t style;
    int8_t link;
} TextSpan;

typedef struct MessageLink {
    char url[200];
} MessageLink;

typedef struct TextStyle {
    const TextSpan *spans;
    size_t count;
    bool reveal;
    int64_t hit_message_id;
} TextStyle;

enum { MAX_VIDEO_COPIES = 5, MINI_CAPACITY = 1400 };

/* A smaller copy of a video that Telegram offers. */
typedef struct VideoCopy {
    int file_id;
    int height;
} VideoCopy;

typedef struct Message {
    int64_t id;
    int64_t date;
    char sender[96];
    char text[TEXT_CAPACITY];
    bool outgoing;
    bool photo_message;
    bool media_caption;
    bool send_pending;
    bool send_failed;
    bool retryable;
    bool can_edit;
    bool can_reply;
    bool can_delete;
    bool can_delete_all;
    bool can_pin;
    bool can_forward;
    bool is_pinned;
    int file_id;
    int full_file_id;
    char error_text[192];
    int64_t sender_user_id;
    int64_t sender_chat_id;
    int64_t reply_to_id;
    int64_t reply_chat_id;
    int64_t reply_user_id;
    int reply_state;
    bool reply_quoted;
    char reply_sender[96];
    char reply_text[256];
    char reaction_emoji[6][16];
    int reaction_total[6];
    int reply_count;
    bool has_comments;
    bool reaction_chosen[6];
    size_t reaction_count;
    int media_kind;
    int media_width;
    int media_height;
    int media_duration;
    int64_t media_size;
    int64_t edit_date;
    char forward_from[96];
    int64_t forward_user_id;
    int64_t forward_chat_id; /* where the original is, when Telegram says so */
    int64_t forward_message_id;
    bool service;
    bool spoiler_revealed;
    int64_t album_id;
    bool link_menu;
    TextSpan spans[MAX_TEXT_SPANS];
    uint8_t span_count;
    MessageLink links[MAX_MESSAGE_LINKS];
    uint8_t link_count;
    char media_name[128];
    bool media_named; /* the sender gave the file this name */
    unsigned char waveform[48];
    size_t waveform_count;
    int sticker_format;
    int64_t sticker_set_id;
    VideoCopy copies[MAX_VIDEO_COPIES];
    uint8_t copy_count;
    uint8_t mini[MINI_CAPACITY]; /* tiny JPEG that comes inside the message */
    uint16_t mini_size;
    unsigned layout_generation;
    float layout_key;
    float layout_text_width;
    float layout_text_height;
} Message;

enum {
    QUOTE_READY,
    QUOTE_NEEDED,
    QUOTE_REQUESTED
};

enum {
    MEDIA_NONE,
    MEDIA_PHOTO,
    MEDIA_VIDEO,
    MEDIA_ANIMATION,
    MEDIA_STICKER,
    MEDIA_VOICE,
    MEDIA_AUDIO,
    MEDIA_DOCUMENT,
    MEDIA_VIDEO_NOTE
};

typedef struct User {
    int64_t id;
    char name[192];
    int photo_file_id;
    bool requested;
} User;

typedef struct SearchResult {
    int64_t message_id;
    char sender[96];
    char text[256];
} SearchResult;

typedef struct StoredDraft {
    int64_t chat_id;
    char text[TEXT_CAPACITY];
} StoredDraft;

typedef struct MediaEntry {
    int file_id;
    int edge;
    SDL_Texture *texture;
    float width;
    float height;
    size_t bytes;
    unsigned last_used;
    bool permanent;
} MediaEntry;

typedef enum DownloadState {
    DOWNLOAD_IDLE,
    DOWNLOAD_ACTIVE,
    DOWNLOAD_DONE,
    DOWNLOAD_FAILED
} DownloadState;

typedef struct Download {
    int file_id;
    int priority;
    DownloadState state;
    unsigned attempts;
    unsigned wanted_frame;
    Uint64 requested_tick;
    Uint64 progress_tick;
    Uint64 retry_tick;
    int64_t received;
    int64_t total;
    bool user;
    bool decode_failed;
    char path[1024];
} Download;

typedef struct EmojiIcon {
    char text[32];
    int size;
    SDL_Texture *texture;
    Uint64 last_used;
} EmojiIcon;

typedef enum HitKind {
    HIT_NONE,
    HIT_BLOCK,
    HIT_MISC,
    HIT_CHAT_SEARCH,
    HIT_SAVED,
    HIT_ARCHIVE,
    HIT_CHAT_ROW,
    HIT_CHAT_SCROLLBAR,
    HIT_HEADER,
    HIT_MESSAGE,
    HIT_MEDIA,
    HIT_REACTION,
    HIT_RETRY,
    HIT_JUMP,
    HIT_REPLY_QUOTE,
    HIT_HISTORY_RETRY,
    HIT_LINK,
    HIT_VIEWER_STEP,
    HIT_CHAT_MENU_ITEM,
    HIT_LEAVE_CONFIRM,
    HIT_LEAVE_CANCEL,
    HIT_FOLDER_TAB,
    HIT_PROFILE_BUTTON,
    HIT_TOAST,
    HIT_TOAST_CLOSE,
    HIT_TOAST_RETRY,
    HIT_PICKER_OPEN,
    HIT_PICKER_TAB,
    HIT_PICKER_STRIP,
    HIT_PICKER_CELL,
    HIT_PICKER_SEND,
    HIT_PICKER_BACK,
    HIT_TOPIC_ROW,
    HIT_COMMENTS,
    HIT_AUDIO_TOGGLE,
    HIT_AUDIO_CLOSE,
    HIT_AUDIO_SEEK,
    HIT_VIDEO_TOGGLE,
    HIT_VIDEO_SEEK,
    HIT_VIDEO_CLOSE,
    HIT_VIDEO_MUTE,
    HIT_VIDEO_VOLUME,
    HIT_VIEWER_FULLSCREEN,
    HIT_VIEWER_SAVE,
    HIT_VIEWER_OPEN_WITH,
    HIT_VIEWER_ROTATE,
    HIT_VIEWER_ACTUAL,
    HIT_ATTACH_FILE,
    HIT_ATTACH_PHOTO,
    HIT_COMPOSER,
    HIT_SEND,
    HIT_REPLY_CANCEL,
    HIT_MENU_ITEM,
    HIT_MISC_ITEM,
    HIT_DETAILS_CLOSE,
    HIT_DETAILS_COPY,
    HIT_FORWARD_CLOSE,
    HIT_FORWARD_CHAT,
    HIT_FORWARD_OPTION,
    HIT_FORWARD_ORIGIN,
    HIT_SEARCH_QUERY,
    HIT_SEARCH_SUBMIT,
    HIT_SEARCH_RESULT,
    HIT_SEARCH_PREVIOUS,
    HIT_SEARCH_MORE,
    HIT_DELETE_CANCEL,
    HIT_DELETE_CONFIRM,
    HIT_SETTINGS_BACK,
    HIT_SETTINGS_ROW,
    HIT_PICKER_PARENT,
    HIT_PICKER_CANCEL,
    HIT_PICKER_ROW,
    HIT_PICKER_ACCEPT,
    HIT_READER_CLOSE,
    HIT_VIEWER_CLOSE,
    HIT_VIEWER_IMAGE,
    HIT_VIEWER_ZOOM,
    HIT_AUTH_FIELD,
    HIT_AUTH_CONTINUE,
    HIT_AUTH_QR
} HitKind;

enum {
    ACTION_READ = 1,
    ACTION_MEDIA,
    ACTION_REACT,
    ACTION_RETRY,
    ACTION_REPLY,
    ACTION_FORWARD,
    ACTION_EDIT,
    ACTION_PIN,
    ACTION_DELETE,
    ACTION_COPY,
    ACTION_DETAILS,
    ACTION_GOTO_REPLY,
    ACTION_GOTO_ORIGIN,
    ACTION_SELECT,
    ACTION_OPEN_LINK,
    ACTION_SPOILER,
    ACTION_COMMENTS,
    ACTION_MODERATE
};

typedef struct Hit {
    SDL_FRect rect;
    HitKind kind;
    int64_t value;
    size_t index;
} Hit;

typedef struct ChatLayout {
    Box status;
    Box footer;
    Box left;
    Box left_body;
    Box right;
    Box right_body;
    Box search;
    Box misc;
    Box saved;
    Box archive;
    Box folders;
    Box list;
    Box messages;
    Box reply;
    Box composer;
    float row_height;
    int pixel_scale;
} ChatLayout;

typedef struct TextTexture {
    char *text;
    TTF_Font *font;
    SDL_Color color;
    SDL_Texture *texture;
    int wrap_width;
    int width;
    int height;
    Uint32 hash;
    Uint64 last_used;
} TextTexture;

typedef struct FileChoice {
    char name[256];
    bool directory;
} FileChoice;

typedef enum KeyboardFocus {
    FOCUS_CHATS,
    FOCUS_MISC,
    FOCUS_CHAT_SEARCH,
    FOCUS_SAVED,
    FOCUS_ARCHIVE,
    FOCUS_FOLDERS,
    FOCUS_CHAT_QUERY,
    FOCUS_HEADER,
    FOCUS_MESSAGES,
    FOCUS_COMPOSER,
    FOCUS_REPLY_CANCEL,
    FOCUS_JUMP_LATEST,
    FOCUS_SEARCH_QUERY,
    FOCUS_SEARCH_SUBMIT,
    FOCUS_SEARCH_RESULTS,
    FOCUS_SEARCH_PREVIOUS,
    FOCUS_SEARCH_MORE
} KeyboardFocus;

typedef struct ReadingPosition {
    int64_t chat_id;
    int64_t message_id;
} ReadingPosition;

enum {
    PICKER_EMOJI,
    PICKER_STICKERS,
    PICKER_GIFS,
    PICKER_TABS,
    MAX_PICKER_ITEMS = 120,
    MAX_STICKER_PACKS = 48,
    MAX_RECENT_EMOJI = 24
};

enum {
    STICKER_STATIC = 1,
    STICKER_LOTTIE,
    STICKER_VIDEO,
    MAX_INLINE_CLIPS = 8
};

typedef struct Clip Clip;
typedef struct AudioPlayer AudioPlayer;

typedef struct InlineClip {
    int file_id;
    Clip *clip;
    uint64_t start_tick;
    uint64_t used_tick;
} InlineClip;

typedef struct PickerItem {
    int file_id;
    int preview_file_id;
    int width;
    int height;
    int format; /* sticker format, 0 for GIFs */
    int64_t size;
    char emoji[32];
    char result_id[96];
} PickerItem;

typedef struct StickerPack {
    int64_t id;
    char title[64];
    char name[64];
    bool installed;
} StickerPack;

enum { FRAME_HISTORY = 120 };

typedef enum FrameSegment {
    FRAME_INPUT,
    FRAME_UPDATES,
    FRAME_WORK,
    FRAME_DRAW,
    FRAME_PRESENT,
    FRAME_SEGMENTS
} FrameSegment;

typedef struct FrameStats {
    Uint64 start_ns;
    Uint64 mark_ns;
    Uint64 previous_start_ns;
    float refresh_ms;
    float interval_ms[FRAME_HISTORY];
    float segment_ms[FRAME_HISTORY][FRAME_SEGMENTS];
    unsigned text_renders[FRAME_HISTORY];
    unsigned uploads[FRAME_HISTORY];
    unsigned updates[FRAME_HISTORY];
    unsigned rects[FRAME_HISTORY];
    unsigned textures[FRAME_HISTORY];
    size_t head;
    size_t filled;
    unsigned current_text_renders;
    unsigned current_uploads;
    unsigned current_updates;
    unsigned current_rects;
    unsigned current_textures;
    unsigned skipped;
    bool overlay;
    bool log;
    Uint64 log_ns;
    float log_worst;
    float log_sum;
    unsigned log_frames;
    unsigned log_missed;
    bool vsync;
    bool idle;
    bool busy;
    float last_cost_ms;
    Uint64 last_draw_ns;
} FrameStats;

typedef struct App {
    SDL_Window *window;
    SDL_Renderer *renderer;
    TTF_Font *font;
    TTF_Font *font_small;
    TTF_Font *font_title;
    TTF_Font *font_bold;
    TTF_Font *emoji_font;
    TTF_Font *glyph_probe;
    TTF_Font *fallback_fonts[MAX_FALLBACK_FONTS];
    size_t fallback_font_count;
    int fallback_face_count;
    TTF_Font *font_italic;
    TTF_Font *font_mono;
    unsigned font_generation;
    EmojiIcon emoji_icons[128];
    size_t emoji_icon_count;
    Uint64 emoji_tick;
    TextTexture text_textures[TEXT_CACHE_SLOTS];
    SDL_Texture *dot_texture;
    Hit hits[MAX_HITS];
    size_t hit_count;
    ChatLayout layout;
    int64_t details_message_id;
    char connection_state[64];
    char screenshot_path[1024];
    unsigned frame_counter;
    FrameStats frames;
    float frame_dt;
    bool demo_bench;
    unsigned demo_bench_step;
    bool demo_mode;
    bool demo_stress;
    int64_t fixed_now;
    unsigned demo_stress_step;
    size_t demo_peak_bytes;
    size_t demo_peak_entries;
    bool ignore_slash_text;
    bool ignore_digit_text; /* the digit that picked a menu row also arrives as text */
    size_t text_texture_bytes;
    Uint64 text_texture_tick;
    int viewer_file_id;
    int viewer_preview_id;
    float viewer_zoom;
    float viewer_pan_x;
    float viewer_pan_y;
    Box viewer_area;
    char viewer_title[128];
    bool viewer_fullscreen;
    bool window_was_fullscreen;
    int viewer_rotation; /* quarter turns */
    float viewer_fit;
    uint64_t controls_tick;
    int save_folder;
    int video_volume; /* 0-100 */
    bool video_muted;
    bool video_dragging;
    bool volume_dragging;
    double video_drag_fraction;
    Box video_seek_box;
    Box video_volume_box;
    int64_t viewer_message_id;
    MediaEntry media[MEDIA_SLOTS];
    size_t media_count;
    size_t media_bytes;
    size_t media_budget;
    unsigned media_decodes;
    Download downloads[DOWNLOAD_SLOTS];
    size_t download_count;
    QRcode *qr_code;
    TdClient *td;
    Chat chats[MAX_CHATS];
    User users[1000];
    Message messages[MAX_MESSAGES];
    GroupInfo groups[MAX_GROUPS];
    size_t group_count;
    ThreadKind thread_kind;
    int64_t thread_id;
    bool thread_general;
    int64_t thread_origin_chat_id;
    int64_t thread_origin_message_id;
    int thread_generation;
    char thread_title[160];
    bool topics_open;
    bool topics_loading;
    bool topics_exhausted;
    bool topics_reveal;
    int topics_generation;
    int64_t topics_chat_id;
    int64_t topics_offset_date;
    int64_t topics_offset_message_id;
    int64_t topics_offset_topic_id;
    Topic topics[MAX_TOPICS];
    size_t topic_count;
    size_t topic_selected;
    float topic_scroll;
    ThreadDraft thread_drafts[MAX_THREAD_DRAFTS];
    size_t thread_draft_count;
    int chat_menu_mode;
    int64_t moderation_user_id;
    char moderation_name[96];
    int confirm_moderation;
    SearchResult search_results[MAX_SEARCH_RESULTS];
    StoredDraft drafts[MAX_CHATS];
    size_t chat_count;
    size_t user_count;
    size_t search_result_count;
    size_t search_result_offset;
    size_t draft_count;
    size_t message_count;
    size_t message_scroll;
    float message_offset;
    float scroll_pending;
    float scroll_velocity;
    float drag_velocity;
    uint64_t drag_tick;
    int64_t revealed_message_id;
    float chat_scroll_target;
    float chat_scroll_seen;
    size_t selected_chat;
    KeyboardFocus keyboard_focus;
    size_t focus_index;
    size_t misc_selected;
    size_t auth_selected;
    size_t search_selected;
    size_t input_cursor;
    int64_t focused_message_id;
    bool keyboard_mode;
    bool composer_editing;
    bool delete_confirm_selected;
    float chat_scroll;
    int64_t active_chat_id;
    int64_t oldest_message_id;
    int64_t history_generation;
    int64_t search_generation;
    int64_t search_next_from_id;
    int64_t replying_to_id;
    int64_t editing_message_id;
    bool editing_caption;
    int64_t action_message_id;
    int64_t reader_message_id;
    float reader_scroll;
    bool forward_open;
    int64_t forward_from_chat;
    int64_t forward_ids[MAX_FORWARD_MESSAGES];
    size_t forward_count;
    size_t forward_total;   /* before any turned out not to be forwardable */
    int64_t forward_order[MAX_CHATS + 1]; /* fixed while the window is open, so rows don't move under the cursor */
    size_t forward_order_count;
    unsigned forward_session;
    size_t forward_unchecked; /* messages Telegram hasn't said may be forwarded */
    bool forward_queued;      /* send as soon as it has */
    bool forward_from_selection;
    int64_t forward_targets[MAX_FORWARD_CHATS];
    size_t forward_ticked_count;
    char forward_query[64];
    char forward_comment[512];
    int forward_focus;
    size_t forward_selected;
    size_t forward_scroll;
    size_t forward_rows;
    bool forward_hide_sender;
    bool forward_hide_captions;
    int forward_pending; /* chats Telegram hasn't answered for yet */
    int forward_done;
    bool forward_partial;
    int64_t forward_last_chat;
    int64_t selection_chat_id;
    int64_t selection_ids[MAX_FORWARD_MESSAGES];
    size_t selection_count;
    size_t menu_selection;
    size_t settings_selected;
    int search_total_count;
    int64_t my_user_id;
    int font_scale_index;
    int settings_page;
    Uint32 file_event_type;
    Uint32 wake_event_type;
    Uint64 draft_save_tick;
    char auth_state[96];
    char qr_link[1024];
    char input[TEXT_CAPACITY];
    char search[256];
    char message_query[256];
    char reply_sender[96];
    char reply_text[256];
    char status[512];
    char draft_path[1024];
    char settings_path[1024];
    char positions_path[1024];
    ReadingPosition reading_positions[MAX_READING_POSITIONS];
    size_t reading_position_count;
    bool positions_dirty;
    float action_menu_x;
    float action_menu_y;
    float pointer_x;
    float pointer_y;
    float mouse_press_x;
    float mouse_press_y;
    float mouse_last_y;
    float mouse_drag_remainder;
    float mouse_last_x;
    int file_send_kind;
    int64_t file_send_chat_id;
    char file_send_caption[TEXT_CAPACITY];
    FileChoice *file_choices;
    size_t file_choice_count;
    size_t file_choice_capacity;
    size_t file_choice_selected;
    size_t file_choice_offset;
    char file_choice_path[1024];
    char file_choice_status[128];
    bool file_picker_open;
    bool authenticated;
    bool running;
    bool ignore_q_text;
    bool qr_requested;
    bool search_focused;
    bool chat_search_open;
    bool misc_open;
    bool history_loading;
    bool history_older;
    bool history_exhausted;
    bool chat_list_loading;
    bool chat_list_exhausted;
    bool message_search_open;
    bool message_search_focused;
    bool message_search_loading;
    bool history_jump_pending;
    bool history_newer;
    bool history_at_newest;
    int64_t history_anchor_id;
    int64_t unread_after_id;
    int64_t jump_back[8];
    size_t jump_back_count;
    bool history_failed;
    unsigned history_attempts;
    unsigned history_empty_pages;
    bool history_repeating;
    Uint64 history_request_tick;
    char history_request[320];
    char pending_invite[200];
    int64_t link_message_id;
    bool show_archive;
    ChatFolder folders[MAX_FOLDERS];
    size_t folder_count;
    int active_folder_id;
    int scope_mute_for[3];
    bool chat_menu_open;
    int64_t chat_menu_chat_id;
    size_t chat_menu_selection;
    float chat_menu_x;
    float chat_menu_y;
    bool leave_confirmation;
    bool leave_confirm_selected;
    int64_t leave_chat_id;
    char global_query[256];
    uint64_t search_changed_tick;
    int global_search_generation;
    bool public_pending;
    bool found_pending;
    int64_t public_results[MAX_SEARCH_EXTRA];
    size_t public_count;
    FoundMessage found_messages[MAX_SEARCH_EXTRA];
    size_t found_count;
    char last_request[2048];
    bool profile_open;
    Profile profile;
    size_t profile_selection;
    bool profile_editing;
    bool profile_edit_bio;
    char profile_edit[256];
    bool confirm_sign_out;
    bool signing_out;
    bool td_restart;
    Toast toasts[MAX_TOASTS];
    size_t toast_count;
    bool notify_toasts;
    bool notify_sound;
    int notify_events[NOTIFY_EVENTS];
    int preview_before_send;
    SDL_AudioStream *tone_stream;
    uint64_t tone_tick;
    Performance performance;
    SDL_AtomicInt benchmark_result;
    SDL_Thread *benchmark_thread;
    size_t settings_scroll;
    SDL_Thread *frame_thread; /* saves the first frame of a video that came without a thumbnail */
    SDL_AtomicInt frame_state;
    int frame_file_id;
    int frame_failed[16];
    size_t frame_failed_count;
    char frame_source[1024];
    char frame_target[1024];
    char frames_path[1024];
    int settings_confirm; /* row waiting for a second Enter, plus one */
    int storage_limit_mb; /* 0 = no limit */
    int storage_max_age_days;
    bool storage_changed; /* new limits wait until the Storage page is left */
    int save_wait_file; /* the original a save is waiting for */
    int storage_typed;
    int64_t storage_bytes[6];
    int64_t storage_free;
    int64_t storage_downloaded;
    uint64_t storage_checked_tick;
    bool storage_known;
    bool storage_pending;
    bool storage_cleaned;
    bool storage_age_due;
    char details_receipt[96];
    bool picker_open;
    int picker_tab;
    int picker_row;
    size_t picker_strip;
    size_t picker_index;
    size_t picker_scroll;
    size_t picker_columns;
    size_t picker_rows;
    Box picker_area;
    bool picker_preview; /* the chosen item is shown large, waiting for SEND */
    size_t picker_animations_left;
    PickerItem picker_items[MAX_PICKER_ITEMS];
    size_t picker_item_count;
    bool picker_loading;
    int64_t picker_generation;
    StickerPack sticker_packs[MAX_STICKER_PACKS];
    size_t sticker_pack_count;
    char gif_query[64];
    bool gif_query_editing;
    int64_t gif_bot_id;
    int64_t gif_query_id;
    char recent_emoji[MAX_RECENT_EMOJI][16];
    size_t recent_emoji_count;
    bool recent_emoji_dirty;
    char emoji_path[1024];
    int64_t typing_chat_id;
    InlineClip inline_clips[MAX_INLINE_CLIPS];
    AudioPlayer *audio;
    int64_t audio_message_id;
    int64_t audio_chat_id;
    int audio_file_id;
    char audio_title[128];
    double audio_length;
    int64_t audio_pending_message_id;
    int audio_pending_file_id;
    bool video_open;
    int64_t video_message_id;
    int video_file_id;
    char video_title[128];
    Clip *video_clip;
    AudioPlayer *video_audio;
    bool video_paused;
    bool video_failed;
    double video_base;
    double video_length;
    uint64_t video_tick;
    uint64_t typing_tick;
    bool archive_loading;
    bool archive_exhausted;
    bool drafts_dirty;
    bool delete_confirmation;
    bool message_action_open;
    bool chat_action_open;
    bool photo_viewer_open;
    bool pointer_seen;
    bool mouse_left_down;
    bool mouse_press_pending;
    bool mouse_press_polled;
    bool mouse_dragging;
    bool compact_rows;
    bool reduced_motion;
    bool motion_frozen; /* demo: every animation stands half way */
    uint64_t motion_now;
    MotionItem motion_items[MAX_MOTION_ITEMS];
    size_t motion_next;
    MotionGhost motion_ghosts[MAX_MOTION_GHOSTS];
    size_t motion_ghost_next;
    MotionSlideState motion_slides[SLIDE_COUNT];
    MotionWindow motion_windows[WINDOW_COUNT];
    MotionWindow *motion_window;
    bool motion_window_drawn;
    bool motion_scaled;
    char motion_sent[256];
    Typist typists[MAX_TYPISTS];
    bool settings_open;
} App;

static const SDL_Color C_BG = {42, 42, 42, 255};
static const SDL_Color C_PANEL = {247, 247, 247, 255};
static const SDL_Color C_ROW = {164, 164, 164, 255};
static const SDL_Color C_LINE = {17, 17, 17, 255};
static const SDL_Color C_ACCENT = {251, 168, 44, 255};
static const SDL_Color C_TEXT = {17, 17, 17, 255};
static const SDL_Color C_MUTED = {52, 52, 52, 255};
static const SDL_Color C_SOFT = {96, 96, 96, 255};
static const SDL_Color C_BUBBLE = {250, 250, 250, 255};
static const SDL_Color C_OUTGOING = {251, 168, 44, 255};
static const SDL_Color C_SEARCH = {255, 255, 255, 255};
static const SDL_Color C_CANVAS = {140, 140, 140, 255};
static const SDL_Color C_WHITE = {255, 255, 255, 255};
static const SDL_Color C_LINK = {22, 72, 168, 255};
static const SDL_Color C_DANGER = {196, 40, 28, 255};
static const SDL_Color C_SAVED = {62, 112, 205, 255};
static const SDL_Color C_ARCHIVE = {216, 198, 152, 255};

typedef struct MessageGeometry {
    float width;
    float height;
    float inner_width;
    float text_width;
    float text_height;
    float sender_height;
    float reply_height;
    float media_height;
    float image_width;
    float image_height;
    float reactions_height;
    float comments_height;
    float status_height;
    float forward_height;
    bool visual;
    bool bare;      /* drawn without a frame */
    bool captioned; /* bare, with a bubble for the rest underneath */
    float info_height;
    size_t album_first;
    size_t album_count;
    size_t caption_index;
} MessageGeometry;

typedef struct MenuGeometry {
    float x;
    float y;
    float w;
    float row;
    size_t rows;
    bool separator;
} MenuGeometry;

#endif
