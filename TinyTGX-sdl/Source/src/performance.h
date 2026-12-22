#ifndef TINYTG_PERFORMANCE_H
#define TINYTG_PERFORMANCE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdio.h>

typedef enum PerformancePreset {
    PRESET_AUTO,
    PRESET_LOW,
    PRESET_BALANCED,
    PRESET_HIGH,
    PRESET_CUSTOM
} PerformancePreset;

typedef enum HardwareDecoding {
    HARDWARE_OFF,
    HARDWARE_AUTO,
    HARDWARE_VAAPI,
    HARDWARE_VDPAU
} HardwareDecoding;

typedef enum DecoderShortcuts {
    SHORTCUTS_OFF,
    SHORTCUTS_WHEN_BEHIND,
    SHORTCUTS_ALWAYS
} DecoderShortcuts;

typedef enum AudioOutput {
    AUDIO_OUTPUT_AUTO,
    AUDIO_OUTPUT_PIPEWIRE,
    AUDIO_OUTPUT_PULSE,
    AUDIO_OUTPUT_ALSA
} AudioOutput;

enum { QUALITY_LOWEST = 0, QUALITY_ORIGINAL = 4 };

typedef struct Performance {
    int preset;
    int measured_preset; /* what Auto picked; 0 until the CPU has been measured */
    int measured_fps;
    int video_quality;
    int hardware;
    int shortcuts;
    bool drop_late;
    int threads; /* 0 = one per core */
    int animated;
    int audio_buffer_ms;
    int cache_mb;
    int audio_output;
    int motion; /* 0 none, 1 the cheap ones, 2 all */
} Performance;

typedef enum PerformanceRow {
    PERFORMANCE_PRESET,
    PERFORMANCE_MEASURE,
    PERFORMANCE_QUALITY,
    PERFORMANCE_HARDWARE,
    PERFORMANCE_SHORTCUTS,
    PERFORMANCE_DROP_LATE,
    PERFORMANCE_THREADS,
    PERFORMANCE_ANIMATED,
    PERFORMANCE_MOTION,
    PERFORMANCE_AUDIO_BUFFER,
    PERFORMANCE_AUDIO_OUTPUT,
    PERFORMANCE_CACHE,
    PERFORMANCE_ROWS
} PerformanceRow;

void performance_defaults(Performance *performance);
void performance_apply_preset(Performance *performance, int preset);
/* Decoded frames per second and cores to a preset. */
int performance_classify(int fps, int cores);
void performance_measured(Performance *performance, int fps, int cores);
/* Encodes a few small frames in memory and times decoding them. Blocks; run it on a thread. */
int performance_benchmark(void);
void performance_step(Performance *performance, PerformanceRow row, int direction);
const char *performance_label(PerformanceRow row);
const char *performance_detail(const Performance *performance, PerformanceRow row, char *buffer, size_t capacity);
/* Largest picture height for a quality setting; 0 means the original. */
int performance_quality_height(int quality);
/* Hands the settings to the decoder and the audio player. Applies to what is opened next. */
void performance_configure(const Performance *performance);
/* SDL driver list for the audio output, or NULL to leave SDL's own order. */
const char *performance_audio_driver(int output, bool pipewire_running, bool pulse_running);
void performance_write(const Performance *performance, FILE *file);
bool performance_read(Performance *performance, const char *key, int value);

#endif
