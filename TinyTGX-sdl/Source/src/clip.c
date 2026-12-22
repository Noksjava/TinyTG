#include "clip.h"
#include "performance.h"

#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
#include <libavutil/hwcontext.h>
#include <libavutil/imgutils.h>
#include <SDL3_image/SDL_image.h>
#include <libswscale/swscale.h>
#include <math.h>
#include <rlottie_capi.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <zlib.h>

enum {
    CLIP_RING = 3,
    SMALL_CLIP_EDGE = 400 /* stickers and GIFs in the chat aren't worth a hardware decoder */
};

static ClipSettings clip_settings = {HARDWARE_AUTO, SHORTCUTS_WHEN_BEHIND, true, 0};
/* Device type that worked or was refused before, so Auto probes once: -1 unknown, 0 none. */
static int probed_device = -1;

typedef struct ClipFrame {
    uint8_t *pixels;
    double pts;
    bool full;
} ClipFrame;

struct Clip {
    ClipKind kind;
    char *path;
    int max_edge;
    bool loop;
    SDL_Thread *thread;
    SDL_Mutex *mutex;
    SDL_Condition *wake;
    bool stopping;
    bool failed;
    bool ended;
    bool has_audio;
    double duration;
    double seek_target;
    bool seek_pending;
    int width;
    int height;
    ClipFrame ring[CLIP_RING];
    size_t read_index;
    size_t write_index;
    SDL_Texture *texture;
    bool shown;
    double shown_pts;
    AVFormatContext *format;
    AVCodecContext *codec;
    struct SwsContext *scaler;
    int stream;
    AVFrame *frame;
    AVPacket *packet;
    double loop_offset;
    double last_pts;
    bool pass_decoded; /* this time through the file gave at least one frame */
    ClipSettings settings;
    bool planar;
    AVBufferRef *device;
    enum AVPixelFormat device_format;
    AVFrame *transfer;
    const AVCodec *decoder;
    double clock;
    bool clock_known;
    bool hurrying;
    size_t dropped;
    double last_shown;
    Lottie_Animation *lottie;
    size_t lottie_frames;
    double lottie_rate;
    size_t lottie_step;
    size_t lottie_index;
};

static int clip_worker(void *data);
static bool open_video(Clip *clip);
static bool open_lottie(Clip *clip);
static bool open_codec(Clip *clip, bool hardware);
static bool decode_video_frame(Clip *clip, uint8_t *pixels, double *pts, double skip_before);
static size_t frame_bytes(const Clip *clip);
static bool render_lottie_frame(Clip *clip, uint8_t *pixels, double *pts);
static void fit_size(int source_w, int source_h, int max_edge, int *out_w, int *out_h);
static char *inflate_file(const char *path);
static void clear_ring(Clip *clip);

void clip_configure(const ClipSettings *settings)
{
    if (settings->hardware != clip_settings.hardware) probed_device = -1;
    clip_settings = *settings;
    av_log_set_level(AV_LOG_FATAL); /* failed probes would print into the terminal */
}

/* A planar frame is a full-size Y plane followed by quarter-size U and V planes. */
static size_t frame_bytes(const Clip *clip)
{
    const size_t w = (size_t)clip->width;
    const size_t h = (size_t)clip->height;
    return clip->planar ? w * h + ((w + 1U) / 2U) * ((h + 1U) / 2U) * 2U : w * h * 4U;
}

Clip *clip_open(const char *path, ClipKind kind, int max_edge, bool loop)
{
    if (path == NULL || path[0] == '\0') return NULL;
    Clip *clip = calloc(1U, sizeof(*clip));
    if (clip == NULL) return NULL;
    clip->kind = kind;
    clip->max_edge = max_edge > 16 ? max_edge : 16;
    clip->loop = loop;
    clip->stream = -1;
    clip->settings = clip_settings;
    clip->path = SDL_strdup(path);
    clip->mutex = SDL_CreateMutex();
    clip->wake = SDL_CreateCondition();
    const bool opened = clip->path != NULL && clip->mutex != NULL && clip->wake != NULL &&
                        (kind == CLIP_LOTTIE ? open_lottie(clip) : open_video(clip));
    if (opened) {
        const size_t bytes = frame_bytes(clip);
        for (size_t i = 0U; i < CLIP_RING; ++i) {
            clip->ring[i].pixels = malloc(bytes);
            if (clip->ring[i].pixels == NULL) clip->failed = true;
        }
        if (!clip->failed) clip->thread = SDL_CreateThread(clip_worker, "tinytg-clip", clip);
    }
    if (!opened || clip->thread == NULL) clip->failed = true;
    return clip;
}

static void fit_size(int source_w, int source_h, int max_edge, int *out_w, int *out_h)
{
    if (source_w <= 0 || source_h <= 0) { *out_w = *out_h = 0; return; }
    const double scale = fmin(1.0, (double)max_edge / (double)(source_w > source_h ? source_w : source_h));
    *out_w = (int)fmax(1.0, floor((double)source_w * scale));
    *out_h = (int)fmax(1.0, floor((double)source_h * scale));
}

static enum AVPixelFormat choose_format(AVCodecContext *codec, const enum AVPixelFormat *formats)
{
    const Clip *clip = codec->opaque;
    for (const enum AVPixelFormat *format = formats; *format != AV_PIX_FMT_NONE; ++format)
        if (*format == clip->device_format) return *format;
    return avcodec_default_get_format(codec, formats);
}

static bool open_device(Clip *clip)
{
    enum AVHWDeviceType types[2] = {AV_HWDEVICE_TYPE_VAAPI, AV_HWDEVICE_TYPE_VDPAU};
    size_t count = 2U;
    if (clip->settings.hardware == HARDWARE_VAAPI) count = 1U;
    else if (clip->settings.hardware == HARDWARE_VDPAU) { types[0] = AV_HWDEVICE_TYPE_VDPAU; count = 1U; }
    if (probed_device == 0) return false;
    if (probed_device > 0) { types[0] = (enum AVHWDeviceType)probed_device; count = 1U; }
    for (size_t i = 0U; i < count; ++i) {
        for (int index = 0;; ++index) {
            const AVCodecHWConfig *config = avcodec_get_hw_config(clip->decoder, index);
            if (config == NULL) break;
            if (config->device_type != types[i] || (config->methods & AV_CODEC_HW_CONFIG_METHOD_HW_DEVICE_CTX) == 0) continue;
            if (av_hwdevice_ctx_create(&clip->device, types[i], NULL, NULL, 0) < 0) break;
            clip->device_format = config->pix_fmt;
            probed_device = (int)types[i];
            return true;
        }
    }
    /* A codec without a hardware decoder says nothing about the device. */
    if (avcodec_get_hw_config(clip->decoder, 0) != NULL) probed_device = 0;
    return false;
}

static bool open_codec(Clip *clip, bool hardware)
{
    avcodec_free_context(&clip->codec);
    av_buffer_unref(&clip->device);
    clip->device_format = AV_PIX_FMT_NONE;
    if (hardware && !open_device(clip)) return false;
    clip->codec = avcodec_alloc_context3(clip->decoder);
    if (clip->codec == NULL || avcodec_parameters_to_context(clip->codec, clip->format->streams[clip->stream]->codecpar) < 0) return false;
    if (hardware) {
        clip->codec->opaque = clip;
        clip->codec->get_format = choose_format;
        clip->codec->hw_device_ctx = av_buffer_ref(clip->device);
        clip->codec->thread_count = 1;
    } else {
        const int cores = SDL_GetNumLogicalCPUCores();
        clip->codec->thread_count = clip->max_edge <= SMALL_CLIP_EDGE ? 1 : (clip->settings.threads > 0 ? clip->settings.threads : SDL_clamp(cores, 1, 8));
    }
    if (clip->settings.shortcuts == SHORTCUTS_ALWAYS) {
        clip->codec->flags2 |= AV_CODEC_FLAG2_FAST;
        clip->codec->skip_loop_filter = AVDISCARD_ALL;
    }
    clip->hurrying = false;
    return avcodec_open2(clip->codec, clip->decoder, NULL) >= 0;
}

/* The device refused this video: carry on in software from the same place. */
static bool leave_hardware(Clip *clip)
{
    if (clip->device == NULL) return false;
    probed_device = 0;
    if (!open_codec(clip, false)) return false;
    const AVStream *stream = clip->format->streams[clip->stream];
    const int64_t start = stream->start_time != AV_NOPTS_VALUE ? stream->start_time : 0;
    (void)av_seek_frame(clip->format, clip->stream, start + (int64_t)(clip->last_pts / av_q2d(stream->time_base)), AVSEEK_FLAG_BACKWARD);
    return true;
}

/* Turns decoder shortcuts on while the picture is behind and off again once it has caught up. */
static void hurry(Clip *clip, bool behind)
{
    if (clip->settings.shortcuts != SHORTCUTS_WHEN_BEHIND || clip->device != NULL || behind == clip->hurrying) return;
    clip->hurrying = behind;
    clip->codec->skip_loop_filter = behind ? AVDISCARD_ALL : AVDISCARD_DEFAULT;
    clip->codec->skip_frame = behind ? AVDISCARD_NONREF : AVDISCARD_DEFAULT;
}

static bool convert_frame(Clip *clip, AVFrame *frame, uint8_t *pixels)
{
    uint8_t *planes[4] = {pixels, NULL, NULL, NULL};
    int strides[4] = {clip->width * 4, 0, 0, 0};
    if (clip->planar) {
        const int half = (clip->width + 1) / 2;
        planes[1] = pixels + (size_t)clip->width * (size_t)clip->height;
        planes[2] = planes[1] + (size_t)half * (size_t)((clip->height + 1) / 2);
        strides[0] = clip->width;
        strides[1] = strides[2] = half;
        if ((frame->format == AV_PIX_FMT_YUV420P || frame->format == AV_PIX_FMT_YUVJ420P) &&
            frame->width == clip->width && frame->height == clip->height) {
            av_image_copy(planes, strides, (const uint8_t *const *)frame->data, frame->linesize, AV_PIX_FMT_YUV420P, clip->width, clip->height);
            return true;
        }
    }
    clip->scaler = sws_getCachedContext(clip->scaler, frame->width, frame->height, (enum AVPixelFormat)frame->format,
                                        clip->width, clip->height, clip->planar ? AV_PIX_FMT_YUV420P : AV_PIX_FMT_RGBA,
                                        SWS_FAST_BILINEAR, NULL, NULL, NULL);
    if (clip->scaler == NULL) return false;
    sws_scale(clip->scaler, (const uint8_t *const *)frame->data, frame->linesize, 0, frame->height, planes, strides);
    return true;
}

static bool open_video(Clip *clip)
{
    if (avformat_open_input(&clip->format, clip->path, NULL, NULL) < 0) return false;
    if (avformat_find_stream_info(clip->format, NULL) < 0) return false;
    const AVCodec *decoder = NULL;
    clip->stream = av_find_best_stream(clip->format, AVMEDIA_TYPE_VIDEO, -1, -1, &decoder, 0);
    if (clip->stream < 0 || decoder == NULL) return false;
    AVStream *stream = clip->format->streams[clip->stream];
    const AVDictionaryEntry *alpha = av_dict_get(stream->metadata, "alpha_mode", NULL, 0);
    const bool transparent = alpha != NULL && strcmp(alpha->value, "1") == 0;
    if (transparent) {
        const AVCodec *with_alpha = NULL;
        if (stream->codecpar->codec_id == AV_CODEC_ID_VP9) with_alpha = avcodec_find_decoder_by_name("libvpx-vp9");
        else if (stream->codecpar->codec_id == AV_CODEC_ID_VP8) with_alpha = avcodec_find_decoder_by_name("libvpx");
        if (with_alpha != NULL) decoder = with_alpha;
    }
    clip->has_audio = av_find_best_stream(clip->format, AVMEDIA_TYPE_AUDIO, -1, -1, NULL, 0) >= 0;
    clip->decoder = decoder;
    clip->planar = !transparent;
    const bool hardware = !transparent && clip->max_edge > SMALL_CLIP_EDGE && clip->settings.hardware != HARDWARE_OFF;
    if (!(hardware && open_codec(clip, true)) && !open_codec(clip, false)) return false;
    clip->transfer = av_frame_alloc();
    if (clip->transfer == NULL) return false;
    clip->frame = av_frame_alloc();
    clip->packet = av_packet_alloc();
    if (clip->frame == NULL || clip->packet == NULL) return false;
    fit_size(clip->codec->width, clip->codec->height, clip->max_edge, &clip->width, &clip->height);
    if (clip->format->duration > 0) clip->duration = (double)clip->format->duration / AV_TIME_BASE;
    else if (stream->duration > 0) clip->duration = (double)stream->duration * av_q2d(stream->time_base);
    return clip->width > 0 && clip->height > 0;
}

static char *inflate_file(const char *path)
{
    gzFile file = gzopen(path, "rb");
    if (file == NULL) return NULL;
    size_t capacity = 65536U;
    size_t used = 0U;
    char *data = malloc(capacity);
    while (data != NULL) {
        if (used + 4096U >= capacity) {
            if (capacity >= 16U * 1024U * 1024U) { free(data); data = NULL; break; }
            char *grown = realloc(data, capacity * 2U);
            if (grown == NULL) { free(data); data = NULL; break; }
            data = grown;
            capacity *= 2U;
        }
        const int read = gzread(file, data + used, (unsigned)(capacity - used - 1U));
        if (read < 0) { free(data); data = NULL; break; }
        if (read == 0) break;
        used += (size_t)read;
    }
    gzclose(file);
    if (data != NULL) data[used] = '\0';
    return data;
}

static bool open_lottie(Clip *clip)
{
    char *json = inflate_file(clip->path);
    if (json == NULL) return false;
    clip->lottie = lottie_animation_from_data(json, clip->path, "");
    free(json);
    if (clip->lottie == NULL) return false;
    clip->lottie_frames = lottie_animation_get_totalframe(clip->lottie);
    clip->lottie_rate = lottie_animation_get_framerate(clip->lottie);
    if (clip->lottie_frames == 0U || clip->lottie_rate <= 0.0) return false;
    clip->lottie_step = clip->lottie_rate > 40.0 ? 2U : 1U;
    clip->duration = (double)clip->lottie_frames / clip->lottie_rate;
    size_t source_w = 0U;
    size_t source_h = 0U;
    lottie_animation_get_size(clip->lottie, &source_w, &source_h);
    fit_size((int)source_w, (int)source_h, clip->max_edge, &clip->width, &clip->height);
    return clip->width > 0 && clip->height > 0;
}

/* Says whether to skip a frame because the clock has already passed it. Several a second still get through. */
static bool frame_is_late(Clip *clip, double when)
{
    SDL_LockMutex(clip->mutex);
    const bool known = clip->clock_known;
    const double behind = clip->clock - when;
    SDL_UnlockMutex(clip->mutex);
    const bool late = known && behind > 0.06;
    hurry(clip, late);
    if (!late || !clip->settings.drop_late || clip->max_edge <= SMALL_CLIP_EDGE) return false;
    const double now = (double)SDL_GetTicks() / 1000.0;
    if (now - clip->last_shown > 0.2) { clip->last_shown = now; return false; }
    SDL_LockMutex(clip->mutex);
    ++clip->dropped;
    SDL_UnlockMutex(clip->mutex);
    return true;
}

static bool decode_video_frame(Clip *clip, uint8_t *pixels, double *pts, double skip_before)
{
    AVStream *stream = clip->format->streams[clip->stream];
    for (;;) {
        const int received = avcodec_receive_frame(clip->codec, clip->frame);
        if (received == 0) {
            clip->pass_decoded = true;
            const int64_t stamp = clip->frame->best_effort_timestamp != AV_NOPTS_VALUE ? clip->frame->best_effort_timestamp : clip->frame->pts;
            const int64_t start = stream->start_time != AV_NOPTS_VALUE ? stream->start_time : 0;
            double seconds = stamp != AV_NOPTS_VALUE ? (double)(stamp - start) * av_q2d(stream->time_base) : clip->last_pts + 0.04;
            if (seconds < 0.0) seconds = 0.0;
            clip->last_pts = seconds;
            const double when = clip->loop_offset + seconds;
            if (when + 0.05 < skip_before) { av_frame_unref(clip->frame); continue; }
            if (skip_before < 0.0 && frame_is_late(clip, when)) { av_frame_unref(clip->frame); continue; }
            AVFrame *source = clip->frame;
            if (clip->device != NULL && clip->frame->format == clip->device_format) {
                av_frame_unref(clip->transfer);
                if (av_hwframe_transfer_data(clip->transfer, clip->frame, 0) < 0) {
                    av_frame_unref(clip->frame);
                    if (leave_hardware(clip)) continue;
                    return false;
                }
                source = clip->transfer;
            }
            if (!convert_frame(clip, source, pixels)) return false;
            *pts = when;
            av_frame_unref(clip->frame);
            return true;
        }
        if (received == AVERROR_EOF) {
            SDL_LockMutex(clip->mutex);
            const bool stopping = clip->stopping;
            SDL_UnlockMutex(clip->mutex);
            /* Without a single frame, starting over would go on for ever. */
            if (!clip->loop || stopping || !clip->pass_decoded) return false;
            clip->pass_decoded = false;
            const double length = clip->duration > 0.0 ? clip->duration : clip->last_pts + 0.04;
            clip->loop_offset += fmax(length, clip->last_pts + 0.02);
            clip->last_pts = 0.0;
            if (av_seek_frame(clip->format, clip->stream, stream->start_time != AV_NOPTS_VALUE ? stream->start_time : 0, AVSEEK_FLAG_BACKWARD) < 0)
                return false;
            avcodec_flush_buffers(clip->codec);
            continue;
        }
        if (received != AVERROR(EAGAIN)) {
            if (leave_hardware(clip)) continue;
            return false;
        }
        const int read = av_read_frame(clip->format, clip->packet);
        if (read < 0) {
            (void)avcodec_send_packet(clip->codec, NULL);
            continue;
        }
        if (clip->packet->stream_index == clip->stream) (void)avcodec_send_packet(clip->codec, clip->packet);
        av_packet_unref(clip->packet);
    }
}

static bool render_lottie_frame(Clip *clip, uint8_t *pixels, double *pts)
{
    if (clip->lottie_index >= clip->lottie_frames) {
        if (!clip->loop) return false;
        clip->lottie_index = 0U;
        clip->loop_offset += clip->duration;
    }
    lottie_animation_render(clip->lottie, clip->lottie_index, (uint32_t *)(void *)pixels, (size_t)clip->width, (size_t)clip->height,
                            (size_t)clip->width * 4U);
    *pts = clip->loop_offset + (double)clip->lottie_index / clip->lottie_rate;
    clip->lottie_index += clip->lottie_step;
    return true;
}

static void clear_ring(Clip *clip)
{
    for (size_t i = 0U; i < CLIP_RING; ++i) clip->ring[i].full = false;
    clip->read_index = clip->write_index = 0U;
}

static int clip_worker(void *data)
{
    Clip *clip = data;
    for (;;) {
        SDL_LockMutex(clip->mutex);
        while (!clip->stopping && !clip->seek_pending && (clip->ended || clip->ring[clip->write_index].full))
            SDL_WaitCondition(clip->wake, clip->mutex);
        if (clip->stopping) { SDL_UnlockMutex(clip->mutex); break; }
        double target = -1.0;
        if (clip->seek_pending) {
            target = clip->seek_target;
            clip->seek_pending = false;
            clip->ended = false;
            clip->clock_known = false;
            clear_ring(clip);
        }
        const size_t slot = clip->write_index;
        SDL_UnlockMutex(clip->mutex);
        if (target >= 0.0) {
            clip->loop_offset = 0.0;
            if (clip->kind == CLIP_LOTTIE) clip->lottie_index = (size_t)(target * clip->lottie_rate);
            else {
                const int64_t stamp = (int64_t)(target * AV_TIME_BASE);
                (void)av_seek_frame(clip->format, -1, stamp, AVSEEK_FLAG_BACKWARD);
                avcodec_flush_buffers(clip->codec);
            }
        }
        double pts = 0.0;
        bool produced = clip->kind == CLIP_LOTTIE ? render_lottie_frame(clip, clip->ring[slot].pixels, &pts)
                                                  : decode_video_frame(clip, clip->ring[slot].pixels, &pts, target);
        SDL_LockMutex(clip->mutex);
        if (clip->seek_pending) { SDL_UnlockMutex(clip->mutex); continue; }
        if (produced) {
            clip->ring[slot].pts = pts;
            clip->ring[slot].full = true;
            clip->write_index = (slot + 1U) % CLIP_RING;
        } else clip->ended = true;
        SDL_UnlockMutex(clip->mutex);
    }
    return 0;
}

void clip_seek(Clip *clip, double seconds)
{
    if (clip == NULL || clip->failed) return;
    SDL_LockMutex(clip->mutex);
    clip->seek_target = fmax(0.0, seconds);
    clip->seek_pending = true;
    clip->shown = false;
    SDL_SignalCondition(clip->wake);
    SDL_UnlockMutex(clip->mutex);
}

static SDL_Texture *create_texture(const Clip *clip, SDL_Renderer *renderer)
{
    if (!clip->planar)
        return SDL_CreateTexture(renderer, clip->kind == CLIP_LOTTIE ? SDL_PIXELFORMAT_ARGB8888 : SDL_PIXELFORMAT_RGBA32,
                                 SDL_TEXTUREACCESS_STREAMING, clip->width, clip->height);
    const AVCodecParameters *source = clip->format->streams[clip->stream]->codecpar;
    const bool hd = source->color_space == AVCOL_SPC_BT709 || (source->color_space == AVCOL_SPC_UNSPECIFIED && source->height >= 720);
    const SDL_Colorspace colours = source->color_range == AVCOL_RANGE_JPEG ? (hd ? SDL_COLORSPACE_BT709_FULL : SDL_COLORSPACE_JPEG)
                                                                           : (hd ? SDL_COLORSPACE_BT709_LIMITED : SDL_COLORSPACE_BT601_LIMITED);
    const SDL_PropertiesID properties = SDL_CreateProperties();
    (void)SDL_SetNumberProperty(properties, SDL_PROP_TEXTURE_CREATE_COLORSPACE_NUMBER, colours);
    (void)SDL_SetNumberProperty(properties, SDL_PROP_TEXTURE_CREATE_FORMAT_NUMBER, SDL_PIXELFORMAT_IYUV);
    (void)SDL_SetNumberProperty(properties, SDL_PROP_TEXTURE_CREATE_ACCESS_NUMBER, SDL_TEXTUREACCESS_STREAMING);
    (void)SDL_SetNumberProperty(properties, SDL_PROP_TEXTURE_CREATE_WIDTH_NUMBER, clip->width);
    (void)SDL_SetNumberProperty(properties, SDL_PROP_TEXTURE_CREATE_HEIGHT_NUMBER, clip->height);
    SDL_Texture *texture = SDL_CreateTextureWithProperties(renderer, properties);
    SDL_DestroyProperties(properties);
    return texture;
}

SDL_Texture *clip_texture(Clip *clip, SDL_Renderer *renderer, double clock, float *width, float *height)
{
    if (clip == NULL || clip->failed) return NULL;
    if (clip->texture == NULL && renderer != NULL) {
        clip->texture = create_texture(clip, renderer);
        if (clip->texture == NULL) { clip->failed = true; return NULL; }
        (void)SDL_SetTextureBlendMode(clip->texture, clip->kind == CLIP_LOTTIE ? SDL_BLENDMODE_BLEND_PREMULTIPLIED :
                                                      (clip->planar ? SDL_BLENDMODE_NONE : SDL_BLENDMODE_BLEND));
        (void)SDL_SetTextureScaleMode(clip->texture, SDL_SCALEMODE_LINEAR);
    }
    SDL_LockMutex(clip->mutex);
    if (!clip->seek_pending) {
        clip->clock = clock;
        clip->clock_known = true;
    }
    for (;;) {
        ClipFrame *next = &clip->ring[clip->read_index];
        if (!next->full || (clip->shown && next->pts > clock)) break;
        const size_t after = (clip->read_index + 1U) % CLIP_RING;
        const bool newer_due = clip->ring[after].full && clip->ring[after].pts <= clock;
        if (!newer_due) {
            if (clip->texture != NULL) (void)SDL_UpdateTexture(clip->texture, NULL, next->pixels, clip->planar ? clip->width : clip->width * 4);
            clip->shown = true;
            clip->shown_pts = next->pts;
        }
        next->full = false;
        clip->read_index = after;
        SDL_SignalCondition(clip->wake);
        if (!newer_due) break;
    }
    const bool ready = clip->shown;
    SDL_UnlockMutex(clip->mutex);
    if (width != NULL) *width = (float)clip->width;
    if (height != NULL) *height = (float)clip->height;
    return ready ? clip->texture : NULL;
}

bool clip_has_frame(Clip *clip)
{
    if (clip == NULL) return false;
    SDL_LockMutex(clip->mutex);
    const bool ready = clip->shown || clip->ring[clip->read_index].full;
    SDL_UnlockMutex(clip->mutex);
    return ready;
}

bool clip_failed(Clip *clip) { return clip == NULL || clip->failed; }

bool clip_ended(Clip *clip)
{
    if (clip == NULL) return true;
    SDL_LockMutex(clip->mutex);
    const bool ended = clip->ended && !clip->ring[clip->read_index].full;
    SDL_UnlockMutex(clip->mutex);
    return ended;
}

size_t clip_dropped(Clip *clip)
{
    if (clip == NULL) return 0U;
    SDL_LockMutex(clip->mutex);
    const size_t dropped = clip->dropped;
    SDL_UnlockMutex(clip->mutex);
    return dropped;
}

double clip_duration(Clip *clip) { return clip != NULL ? clip->duration : 0.0; }

bool clip_has_audio(Clip *clip) { return clip != NULL && clip->has_audio; }

void clip_close(Clip *clip)
{
    if (clip == NULL) return;
    if (clip->thread != NULL) {
        SDL_LockMutex(clip->mutex);
        clip->stopping = true;
        SDL_SignalCondition(clip->wake);
        SDL_UnlockMutex(clip->mutex);
        SDL_WaitThread(clip->thread, NULL);
    }
    if (clip->texture != NULL) SDL_DestroyTexture(clip->texture);
    for (size_t i = 0U; i < CLIP_RING; ++i) free(clip->ring[i].pixels);
    if (clip->scaler != NULL) sws_freeContext(clip->scaler);
    av_frame_free(&clip->frame);
    av_frame_free(&clip->transfer);
    av_packet_free(&clip->packet);
    avcodec_free_context(&clip->codec);
    av_buffer_unref(&clip->device);
    if (clip->format != NULL) avformat_close_input(&clip->format);
    if (clip->lottie != NULL) lottie_animation_destroy(clip->lottie);
    if (clip->wake != NULL) SDL_DestroyCondition(clip->wake);
    if (clip->mutex != NULL) SDL_DestroyMutex(clip->mutex);
    SDL_free(clip->path);
    free(clip);
}

bool clip_save_frame(const char *video, const char *png, int max_edge)
{
    Clip *clip = clip_open(video, CLIP_VIDEO, SDL_min(max_edge, SMALL_CLIP_EDGE), false);
    for (int i = 0; i < 1000 && !clip_failed(clip) && !clip_has_frame(clip) && !clip_ended(clip); ++i) SDL_Delay(10);
    bool saved = false;
    if (!clip_failed(clip) && clip_has_frame(clip)) {
        SDL_Surface *surface = SDL_CreateSurface(clip->width, clip->height, clip->planar ? SDL_PIXELFORMAT_RGB24 : SDL_PIXELFORMAT_RGBA32);
        if (surface != NULL) {
            const uint8_t *pixels = clip->ring[clip->read_index].pixels;
            const bool converted = SDL_ConvertPixels(clip->width, clip->height, clip->planar ? SDL_PIXELFORMAT_IYUV : SDL_PIXELFORMAT_RGBA32, pixels,
                                                     clip->planar ? clip->width : clip->width * 4, surface->format, surface->pixels, surface->pitch);
            saved = converted && IMG_SavePNG(surface, png);
            SDL_DestroySurface(surface);
        }
    }
    clip_close(clip);
    return saved;
}
