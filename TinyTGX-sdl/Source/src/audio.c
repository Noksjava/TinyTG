#include "audio.h"

#include <SDL3/SDL.h>
#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
#include <libavutil/channel_layout.h>
#include <libavutil/opt.h>
#include <libswresample/swresample.h>
#include <math.h>
#include <stdlib.h>

enum { AUDIO_RATE = 48000, AUDIO_CHANNELS = 2, AUDIO_FRAME_BYTES = AUDIO_CHANNELS * 2 };

static int audio_buffer_ms = 100;

struct AudioPlayer {
    SDL_AudioStream *stream;
    SDL_Thread *thread;
    SDL_Mutex *mutex;
    AVFormatContext *format;
    AVCodecContext *codec;
    SwrContext *resampler;
    AVFrame *frame;
    AVPacket *packet;
    int index;
    double duration;
    double pushed_end;
    double queue_limit;
    double latency;
    double seek_base;
    double seek_target;
    bool seek_pending;
    bool paused;
    bool decoded_all;
    bool stopping;
    bool audio_ready;
};

static int audio_worker(void *data);
static bool open_decoder(AudioPlayer *player, const char *path);
static double queued_seconds(AudioPlayer *player);

static bool open_decoder(AudioPlayer *player, const char *path)
{
    if (avformat_open_input(&player->format, path, NULL, NULL) < 0) return false;
    if (avformat_find_stream_info(player->format, NULL) < 0) return false;
    const AVCodec *decoder = NULL;
    player->index = av_find_best_stream(player->format, AVMEDIA_TYPE_AUDIO, -1, -1, &decoder, 0);
    if (player->index < 0 || decoder == NULL) return false;
    AVStream *stream = player->format->streams[player->index];
    player->codec = avcodec_alloc_context3(decoder);
    if (player->codec == NULL || avcodec_parameters_to_context(player->codec, stream->codecpar) < 0) return false;
    if (avcodec_open2(player->codec, decoder, NULL) < 0) return false;
    AVChannelLayout output = AV_CHANNEL_LAYOUT_STEREO;
    if (swr_alloc_set_opts2(&player->resampler, &output, AV_SAMPLE_FMT_S16, AUDIO_RATE, &player->codec->ch_layout,
                            player->codec->sample_fmt, player->codec->sample_rate, 0, NULL) < 0 ||
        swr_init(player->resampler) < 0) return false;
    player->frame = av_frame_alloc();
    player->packet = av_packet_alloc();
    if (player->format->duration > 0) player->duration = (double)player->format->duration / AV_TIME_BASE;
    else if (stream->duration > 0) player->duration = (double)stream->duration * av_q2d(stream->time_base);
    return player->frame != NULL && player->packet != NULL;
}

void audio_configure(int buffer_ms)
{
    audio_buffer_ms = SDL_clamp(buffer_ms, 50, 500);
}

AudioPlayer *audio_open(const char *path, double start)
{
    if (path == NULL || path[0] == '\0') return NULL;
    AudioPlayer *player = calloc(1U, sizeof(*player));
    if (player == NULL) return NULL;
    player->mutex = SDL_CreateMutex();
    if (player->mutex == NULL || !open_decoder(player, path)) {
        audio_close(player);
        return NULL;
    }
    player->queue_limit = fmax(0.4, (double)audio_buffer_ms * 3.0 / 1000.0);
    char frames[16];
    SDL_snprintf(frames, sizeof(frames), "%d", audio_buffer_ms * AUDIO_RATE / 1000);
    (void)SDL_SetHint(SDL_HINT_AUDIO_DEVICE_SAMPLE_FRAMES, frames);
    if (SDL_InitSubSystem(SDL_INIT_AUDIO)) {
        player->audio_ready = true;
        const SDL_AudioSpec spec = {SDL_AUDIO_S16, AUDIO_CHANNELS, AUDIO_RATE};
        player->stream = SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &spec, NULL, NULL);
    }
    if (player->stream == NULL) {
        audio_close(player);
        return NULL;
    }
    /* What the device has taken but not played yet; without it the picture runs ahead of the sound. */
    SDL_AudioSpec device;
    int device_frames = 0;
    if (SDL_GetAudioDeviceFormat(SDL_GetAudioStreamDevice(player->stream), &device, &device_frames) && device.freq > 0)
        player->latency = SDL_min((double)device_frames / (double)device.freq, 0.5);
    if (start > 0.0) {
        player->seek_target = start;
        player->seek_pending = true;
    }
    player->thread = SDL_CreateThread(audio_worker, "tinytg-audio", player);
    if (player->thread == NULL) {
        audio_close(player);
        return NULL;
    }
    (void)SDL_ResumeAudioStreamDevice(player->stream);
    return player;
}

static double queued_seconds(AudioPlayer *player)
{
    const int queued = SDL_GetAudioStreamQueued(player->stream);
    return queued > 0 ? (double)queued / (double)(AUDIO_RATE * AUDIO_FRAME_BYTES) : 0.0;
}

static int audio_worker(void *data)
{
    AudioPlayer *player = data;
    AVStream *stream = player->format->streams[player->index];
    uint8_t *buffer = NULL;
    int buffer_samples = 0;
    for (;;) {
        SDL_LockMutex(player->mutex);
        const bool stopping = player->stopping;
        const bool seek = player->seek_pending;
        const double target = player->seek_target;
        player->seek_pending = false;
        if (seek) player->decoded_all = false;
        const bool idle = player->decoded_all;
        SDL_UnlockMutex(player->mutex);
        if (stopping) break;
        if (seek) {
            (void)SDL_ClearAudioStream(player->stream);
            (void)av_seek_frame(player->format, -1, (int64_t)(target * AV_TIME_BASE), AVSEEK_FLAG_BACKWARD);
            avcodec_flush_buffers(player->codec);
            swr_close(player->resampler);
            (void)swr_init(player->resampler);
            SDL_LockMutex(player->mutex);
            player->pushed_end = target;
            player->seek_base = target;
            SDL_UnlockMutex(player->mutex);
        }
        if (idle || queued_seconds(player) > player->queue_limit) {
            SDL_Delay(15);
            continue;
        }
        const int received = avcodec_receive_frame(player->codec, player->frame);
        if (received == AVERROR(EAGAIN)) {
            if (av_read_frame(player->format, player->packet) < 0) (void)avcodec_send_packet(player->codec, NULL);
            else {
                if (player->packet->stream_index == player->index) (void)avcodec_send_packet(player->codec, player->packet);
                av_packet_unref(player->packet);
            }
            continue;
        }
        if (received < 0) {
            SDL_LockMutex(player->mutex);
            player->decoded_all = true;
            SDL_UnlockMutex(player->mutex);
            (void)SDL_FlushAudioStream(player->stream);
            continue;
        }
        const int64_t start = stream->start_time != AV_NOPTS_VALUE ? stream->start_time : 0;
        const int64_t stamp = player->frame->best_effort_timestamp;
        const int capacity = swr_get_out_samples(player->resampler, player->frame->nb_samples);
        if (capacity > buffer_samples) {
            uint8_t *grown = realloc(buffer, (size_t)capacity * AUDIO_FRAME_BYTES);
            if (grown == NULL) { av_frame_unref(player->frame); continue; }
            buffer = grown;
            buffer_samples = capacity;
        }
        uint8_t *planes[1] = {buffer};
        const int converted = swr_convert(player->resampler, planes, buffer_samples,
                                          (const uint8_t **)player->frame->extended_data, player->frame->nb_samples);
        av_frame_unref(player->frame);
        if (converted <= 0) continue;
        double begin = stamp != AV_NOPTS_VALUE ? (double)(stamp - start) * av_q2d(stream->time_base) : -1.0;
        SDL_LockMutex(player->mutex);
        const bool stale = player->seek_pending;
        if (!stale) {
            if (begin < 0.0) begin = player->pushed_end;
            player->pushed_end = fmax(player->pushed_end, begin) + (double)converted / AUDIO_RATE;
        }
        SDL_UnlockMutex(player->mutex);
        if (!stale) (void)SDL_PutAudioStreamData(player->stream, buffer, converted * AUDIO_FRAME_BYTES);
    }
    free(buffer);
    return 0;
}

void audio_set_paused(AudioPlayer *player, bool paused)
{
    if (player == NULL) return;
    SDL_LockMutex(player->mutex);
    player->paused = paused;
    SDL_UnlockMutex(player->mutex);
    if (paused) (void)SDL_PauseAudioStreamDevice(player->stream);
    else (void)SDL_ResumeAudioStreamDevice(player->stream);
}

void audio_set_volume(AudioPlayer *player, float volume)
{
    if (player != NULL) (void)SDL_SetAudioStreamGain(player->stream, SDL_clamp(volume, 0.0f, 1.0f));
}

bool audio_paused(AudioPlayer *player)
{
    if (player == NULL) return true;
    SDL_LockMutex(player->mutex);
    const bool paused = player->paused;
    SDL_UnlockMutex(player->mutex);
    return paused;
}

void audio_seek(AudioPlayer *player, double seconds)
{
    if (player == NULL) return;
    if (player->duration > 0.0) seconds = fmin(seconds, fmax(0.0, player->duration - 0.05));
    SDL_LockMutex(player->mutex);
    player->seek_target = fmax(0.0, seconds);
    player->seek_pending = true;
    player->pushed_end = player->seek_target;
    player->seek_base = player->seek_target;
    SDL_UnlockMutex(player->mutex);
    (void)SDL_ClearAudioStream(player->stream);
}

double audio_position(AudioPlayer *player)
{
    if (player == NULL) return 0.0;
    SDL_LockMutex(player->mutex);
    const double end = player->pushed_end;
    const double base = player->seek_base;
    SDL_UnlockMutex(player->mutex);
    const double queued = queued_seconds(player);
    /* The tail has left the queue but is still sounding; let the position reach the end. */
    const double position = end - queued - (queued > 0.0 ? player->latency : 0.0);
    return fmax(position, base);
}

double audio_duration(AudioPlayer *player)
{
    return player != NULL ? player->duration : 0.0;
}

bool audio_finished(AudioPlayer *player)
{
    if (player == NULL) return true;
    SDL_LockMutex(player->mutex);
    const bool decoded = player->decoded_all && !player->seek_pending;
    SDL_UnlockMutex(player->mutex);
    return decoded && SDL_GetAudioStreamQueued(player->stream) == 0;
}

void audio_close(AudioPlayer *player)
{
    if (player == NULL) return;
    if (player->thread != NULL) {
        SDL_LockMutex(player->mutex);
        player->stopping = true;
        SDL_UnlockMutex(player->mutex);
        SDL_WaitThread(player->thread, NULL);
    }
    if (player->stream != NULL) SDL_DestroyAudioStream(player->stream);
    if (player->audio_ready) SDL_QuitSubSystem(SDL_INIT_AUDIO);
    swr_free(&player->resampler);
    av_frame_free(&player->frame);
    av_packet_free(&player->packet);
    avcodec_free_context(&player->codec);
    if (player->format != NULL) avformat_close_input(&player->format);
    if (player->mutex != NULL) SDL_DestroyMutex(player->mutex);
    free(player);
}
