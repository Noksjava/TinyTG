#include "performance.h"
#include "audio.h"
#include "clip.h"

#include <SDL3/SDL.h>
#include <libavcodec/avcodec.h>
#include <stdlib.h>
#include <string.h>

typedef struct Range {
    const char *key;
    size_t offset;
    int low;
    int high;
} Range;

static const Range ranges[] = {
    {"preset", offsetof(Performance, preset), PRESET_AUTO, PRESET_CUSTOM},
    {"measured_preset", offsetof(Performance, measured_preset), 0, PRESET_HIGH},
    {"measured_fps", offsetof(Performance, measured_fps), 0, 1000000},
    {"video_quality", offsetof(Performance, video_quality), QUALITY_LOWEST, QUALITY_ORIGINAL},
    {"hardware_decoding", offsetof(Performance, hardware), HARDWARE_OFF, HARDWARE_VDPAU},
    {"decoder_shortcuts", offsetof(Performance, shortcuts), SHORTCUTS_OFF, SHORTCUTS_ALWAYS},
    {"decoder_threads", offsetof(Performance, threads), 0, 8},
    {"animated_items", offsetof(Performance, animated), 0, 8},
    {"audio_buffer_ms", offsetof(Performance, audio_buffer_ms), 50, 500},
    {"memory_cache_mb", offsetof(Performance, cache_mb), 32, 512},
    {"audio_output", offsetof(Performance, audio_output), AUDIO_OUTPUT_AUTO, AUDIO_OUTPUT_ALSA},
    {"interface_animations", offsetof(Performance, motion), 0, 2}
};

static void use_values(Performance *performance, int preset)
{
    const bool low = preset == PRESET_LOW;
    const bool high = preset == PRESET_HIGH;
    performance->video_quality = low ? 1 : (high ? QUALITY_ORIGINAL : 3);
    performance->hardware = HARDWARE_AUTO;
    performance->shortcuts = high ? SHORTCUTS_OFF : SHORTCUTS_WHEN_BEHIND;
    performance->drop_late = true;
    performance->threads = 0;
    performance->animated = low ? 1 : (high ? 8 : 3);
    performance->motion = low ? 1 : 2;
    performance->audio_buffer_ms = low ? 200 : 100;
    performance->cache_mb = low ? 48 : (high ? 256 : 96);
}

void performance_defaults(Performance *performance)
{
    memset(performance, 0, sizeof(*performance));
    performance_apply_preset(performance, PRESET_AUTO);
}

void performance_apply_preset(Performance *performance, int preset)
{
    performance->preset = preset;
    if (preset == PRESET_CUSTOM) return;
    /* Not measured yet: assume a middling machine. */
    if (preset == PRESET_AUTO) preset = performance->measured_preset > 0 ? performance->measured_preset : PRESET_BALANCED;
    use_values(performance, preset);
}

int performance_classify(int fps, int cores)
{
    if (fps <= 0) return PRESET_BALANCED;
    if (fps < 400 || (cores <= 2 && fps < 800)) return PRESET_LOW;
    return fps >= 2000 && cores >= 4 ? PRESET_HIGH : PRESET_BALANCED;
}

void performance_measured(Performance *performance, int fps, int cores)
{
    performance->measured_fps = fps;
    performance->measured_preset = performance_classify(fps, cores);
    if (performance->preset == PRESET_AUTO) performance_apply_preset(performance, PRESET_AUTO);
}

int performance_benchmark(void)
{
    enum { WIDTH = 640, HEIGHT = 360, FRAMES = 24 };
    const AVCodec *encoder = avcodec_find_encoder(AV_CODEC_ID_MPEG4);
    const AVCodec *decoder = avcodec_find_decoder(AV_CODEC_ID_MPEG4);
    if (encoder == NULL || decoder == NULL) return 0;
    AVCodecContext *in = avcodec_alloc_context3(encoder);
    AVCodecContext *out = avcodec_alloc_context3(decoder);
    AVFrame *frame = av_frame_alloc();
    AVPacket *packets[FRAMES] = {NULL};
    size_t count = 0U;
    int fps = 0;
    if (in == NULL || out == NULL || frame == NULL) goto done;
    in->width = WIDTH;
    in->height = HEIGHT;
    in->pix_fmt = AV_PIX_FMT_YUV420P;
    in->time_base = (AVRational){1, 25};
    in->bit_rate = 900000;
    if (avcodec_open2(in, encoder, NULL) < 0 || avcodec_open2(out, decoder, NULL) < 0) goto done;
    frame->format = AV_PIX_FMT_YUV420P;
    frame->width = WIDTH;
    frame->height = HEIGHT;
    if (av_frame_get_buffer(frame, 0) < 0) goto done;
    for (int i = 0; i < FRAMES; ++i) {
        if (av_frame_make_writable(frame) < 0) goto done;
        for (int plane = 0; plane < 3; ++plane) {
            const int w = plane == 0 ? WIDTH : WIDTH / 2;
            const int h = plane == 0 ? HEIGHT : HEIGHT / 2;
            for (int y = 0; y < h; ++y)
                for (int x = 0; x < w; ++x)
                    frame->data[plane][y * frame->linesize[plane] + x] = (uint8_t)((x + i * 3) ^ (y + i));
        }
        frame->pts = i;
        if (avcodec_send_frame(in, frame) < 0) goto done;
        while (count < FRAMES) {
            packets[count] = av_packet_alloc();
            if (packets[count] == NULL || avcodec_receive_packet(in, packets[count]) < 0) {
                av_packet_free(&packets[count]);
                break;
            }
            ++count;
        }
    }
    int decoded = 0;
    const uint64_t start = SDL_GetTicksNS();
    for (size_t i = 0U; i < count; ++i) {
        if (avcodec_send_packet(out, packets[i]) < 0) continue;
        while (avcodec_receive_frame(out, frame) == 0) ++decoded;
    }
    const uint64_t spent = SDL_GetTicksNS() - start;
    if (decoded > 0 && spent > 0U) fps = (int)SDL_min((uint64_t)decoded * 1000000000U / spent, 1000000U);
done:
    for (size_t i = 0U; i < count; ++i) av_packet_free(&packets[i]);
    av_frame_free(&frame);
    avcodec_free_context(&in);
    avcodec_free_context(&out);
    return fps;
}

static int cycle(int value, int count, int direction)
{
    return (value + (direction < 0 ? count - 1 : 1)) % count;
}

static int cycle_list(int value, const int *list, int count, int direction)
{
    int index = 0;
    while (index < count - 1 && list[index] < value) ++index;
    /* A value between two entries steps to the nearer one in that direction. */
    if (list[index] != value && direction >= 0) return list[index];
    return list[cycle(index, count, direction)];
}

void performance_step(Performance *performance, PerformanceRow row, int direction)
{
    static const int buffers[] = {50, 100, 150, 200, 300, 400, 500};
    static const int caches[] = {32, 48, 64, 96, 128, 256, 512};
    switch (row) {
    case PERFORMANCE_PRESET:
        performance_apply_preset(performance, performance->preset == PRESET_CUSTOM ? (direction < 0 ? PRESET_HIGH : PRESET_AUTO)
                                                                                  : cycle(performance->preset, PRESET_CUSTOM, direction));
        return;
    case PERFORMANCE_QUALITY: performance->video_quality = cycle(performance->video_quality, QUALITY_ORIGINAL + 1, direction); break;
    case PERFORMANCE_HARDWARE: performance->hardware = cycle(performance->hardware, HARDWARE_VDPAU + 1, direction); break;
    case PERFORMANCE_SHORTCUTS: performance->shortcuts = cycle(performance->shortcuts, SHORTCUTS_ALWAYS + 1, direction); break;
    case PERFORMANCE_DROP_LATE: performance->drop_late = !performance->drop_late; break;
    case PERFORMANCE_THREADS: performance->threads = cycle(performance->threads, 9, direction); break;
    case PERFORMANCE_ANIMATED: performance->animated = cycle(performance->animated, 9, direction); break;
    case PERFORMANCE_MOTION: performance->motion = cycle(performance->motion, 3, direction); break;
    case PERFORMANCE_AUDIO_BUFFER:
        performance->audio_buffer_ms = cycle_list(performance->audio_buffer_ms, buffers, (int)SDL_arraysize(buffers), direction);
        break;
    case PERFORMANCE_CACHE:
        performance->cache_mb = cycle_list(performance->cache_mb, caches, (int)SDL_arraysize(caches), direction);
        break;
    case PERFORMANCE_AUDIO_OUTPUT: /* not about speed, so the preset stays */
        performance->audio_output = cycle(performance->audio_output, AUDIO_OUTPUT_ALSA + 1, direction);
        return;
    case PERFORMANCE_MEASURE:
    case PERFORMANCE_ROWS:
        return;
    }
    performance->preset = PRESET_CUSTOM;
}

const char *performance_label(PerformanceRow row)
{
    static const char *labels[] = {
        "Preset", "Measure this computer", "Video quality", "Hardware decoding", "Decoder shortcuts", "Drop late frames",
        "Decoder threads", "Animated items at once", "Interface animations", "Audio buffer", "Audio output", "Memory cache"
    };
    return (size_t)row < SDL_arraysize(labels) ? labels[row] : "";
}

const char *performance_detail(const Performance *performance, PerformanceRow row, char *buffer, size_t capacity)
{
    static const char *presets[] = {"Auto", "Low", "Balanced", "High", "Custom"};
    static const char *qualities[] = {"Lowest", "Up to 360p", "Up to 480p", "Up to 720p", "Original"};
    static const char *hardware[] = {"Off", "Auto", "VA-API", "VDPAU"};
    static const char *shortcuts[] = {"Off", "When behind", "Always"};
    static const char *outputs[] = {"Auto", "PipeWire", "PulseAudio", "ALSA"};
    switch (row) {
    case PERFORMANCE_PRESET:
        if (performance->preset != PRESET_AUTO) return presets[performance->preset];
        if (performance->measured_preset == 0) return "Auto \xC2\xB7 not measured yet";
        SDL_snprintf(buffer, capacity, "Auto \xC2\xB7 %s", presets[performance->measured_preset]);
        return buffer;
    case PERFORMANCE_MEASURE:
        if (performance->measured_fps == 0) return "Runs once by itself";
        SDL_snprintf(buffer, capacity, "%d test frames a second", performance->measured_fps);
        return buffer;
    case PERFORMANCE_QUALITY: return qualities[performance->video_quality];
    case PERFORMANCE_HARDWARE: return hardware[performance->hardware];
    case PERFORMANCE_SHORTCUTS: return shortcuts[performance->shortcuts];
    case PERFORMANCE_DROP_LATE: return performance->drop_late ? "On" : "Off";
    case PERFORMANCE_THREADS:
        if (performance->threads == 0) return "Auto";
        SDL_snprintf(buffer, capacity, "%d", performance->threads);
        return buffer;
    case PERFORMANCE_ANIMATED:
        if (performance->animated == 0) return "None \xC2\xB7 still pictures";
        SDL_snprintf(buffer, capacity, "%d", performance->animated);
        return buffer;
    case PERFORMANCE_MOTION: return performance->motion == 0 ? "None" : (performance->motion == 1 ? "Fewer" : "All");
    case PERFORMANCE_AUDIO_BUFFER: SDL_snprintf(buffer, capacity, "%d ms", performance->audio_buffer_ms); return buffer;
    case PERFORMANCE_AUDIO_OUTPUT: return outputs[performance->audio_output];
    case PERFORMANCE_CACHE: SDL_snprintf(buffer, capacity, "%d MB", performance->cache_mb); return buffer;
    case PERFORMANCE_ROWS: break;
    }
    return "";
}

int performance_quality_height(int quality)
{
    static const int heights[] = {1, 360, 480, 720, 0};
    return quality >= QUALITY_LOWEST && quality <= QUALITY_ORIGINAL ? heights[quality] : 0;
}

const char *performance_audio_driver(int output, bool pipewire_running, bool pulse_running)
{
    if (output == AUDIO_OUTPUT_PIPEWIRE) return "pipewire";
    if (output == AUDIO_OUTPUT_PULSE) return "pulseaudio";
    if (output == AUDIO_OUTPUT_ALSA) return "alsa";
    if (pipewire_running) return NULL;
    return pulse_running ? "pulseaudio,alsa" : "alsa";
}

static bool runtime_socket(const char *name)
{
    const char *directory = getenv("XDG_RUNTIME_DIR");
    if (directory == NULL || directory[0] == '\0') return false;
    char path[1024];
    SDL_snprintf(path, sizeof(path), "%s/%s", directory, name);
    return SDL_GetPathInfo(path, NULL);
}

void performance_configure(const Performance *performance)
{
    const ClipSettings clips = {
        .hardware = performance->hardware,
        .shortcuts = performance->shortcuts,
        .drop_late = performance->drop_late,
        .threads = performance->threads
    };
    clip_configure(&clips);
    audio_configure(performance->audio_buffer_ms);
#ifdef __linux__
    /* Without a daemon PipeWire only prints errors before SDL gives up on it. */
    const bool pipewire = getenv("PIPEWIRE_REMOTE") != NULL || runtime_socket("pipewire-0");
    const bool pulse = getenv("PULSE_SERVER") != NULL || runtime_socket("pulse/native");
    const char *driver = performance_audio_driver(performance->audio_output, pipewire, pulse);
    /* Lower priority than SDL_AUDIO_DRIVER in the environment. */
    if (driver != NULL) (void)SDL_SetHintWithPriority(SDL_HINT_AUDIO_DRIVER, driver, SDL_HINT_DEFAULT);
    else (void)SDL_ResetHint(SDL_HINT_AUDIO_DRIVER);
#endif
}

void performance_write(const Performance *performance, FILE *file)
{
    for (size_t i = 0U; i < SDL_arraysize(ranges); ++i) {
        int value = 0;
        memcpy(&value, (const char *)performance + ranges[i].offset, sizeof(value));
        fprintf(file, "%s=%d\n", ranges[i].key, value);
    }
    fprintf(file, "drop_late_frames=%d\n", performance->drop_late ? 1 : 0);
}

bool performance_read(Performance *performance, const char *key, int value)
{
    if (strcmp(key, "drop_late_frames") == 0) {
        performance->drop_late = value != 0;
        return true;
    }
    for (size_t i = 0U; i < SDL_arraysize(ranges); ++i) {
        if (strcmp(key, ranges[i].key) != 0) continue;
        if (value >= ranges[i].low && value <= ranges[i].high) memcpy((char *)performance + ranges[i].offset, &value, sizeof(value));
        return true;
    }
    return false;
}
