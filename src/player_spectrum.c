#include "player.h"
#include "audio/kiss_fftr.h"
#include <math.h>
#include <pthread.h>
#include <string.h>

// The analysis reads this many stereo frames of the start of a callback
#define FFT_SIZE 512
#define FRAME_VALUES (FFT_SIZE * 2)

// The levels are in dB below a sine at full scale. A level of 1 is at MAX_DB, thus loud
// music has room above it.
#define MIN_DB -65.0f
#define MAX_DB -15.0f

// The magnitude that the FFT gives for a sine at full scale: half the frame, times 0.5
// for the Hann window.
#define FULL_SCALE_MAGNITUDE (FFT_SIZE / 4.0f)

// Music has less energy in each bin as the frequency goes up. This gain per octave from
// TILT_PIVOT_HZ keeps the levels of a typical mix at one height.
#define TILT_DB_PER_OCTAVE 4.5f
#define TILT_PIVOT_HZ 1000.0f

#define MIN_FREQ_HZ 80.0f
#define MAX_FREQ_HZ 16000.0f
#define FREQ_DISTRIBUTION 0.6f  // <1.0 = more ranges for high freq, >1.0 = more ranges for low freq

// The last frame that the audio callback gave. The mutex guards these.
static pthread_mutex_t frame_mutex = PTHREAD_MUTEX_INITIALIZER;
static int16_t frame_samples[FRAME_VALUES];
static int frame_rate = 0;
static uint32_t frame_serial = 0;
static bool frame_valid = false;

// The state of the analysis. Only the reader thread uses it.
static kiss_fftr_cfg fft_cfg = NULL;
static kiss_fft_scalar fft_input[FFT_SIZE];
static kiss_fft_cpx fft_output[FFT_SIZE / 2 + 1];
static float hann_window[FFT_SIZE];
static int16_t analysis_samples[FRAME_VALUES];
static int ranges_rate = 0;
static int bin_ranges[PLAYER_SPECTRUM_LEVELS + 1];
static float tilt_db[PLAYER_SPECTRUM_LEVELS];
static PlayerSpectrum analyzed;

void PlayerSpectrum_capture(const int16_t* samples, int count, int sample_rate) {
    if (!samples) return;
    if (pthread_mutex_trylock(&frame_mutex) != 0) return;

    if (count >= FRAME_VALUES) {
        memcpy(frame_samples, samples, sizeof(frame_samples));
        frame_rate = sample_rate;
        // No frame has the serial 0
        if (++frame_serial == 0) frame_serial = 1;
        frame_valid = true;
    } else {
        frame_valid = false;
    }

    pthread_mutex_unlock(&frame_mutex);
}

static bool allocate_fft(void) {
    if (fft_cfg) return true;
    fft_cfg = kiss_fftr_alloc(FFT_SIZE, 0, NULL, NULL);
    if (!fft_cfg) return false;
    for (int i = 0; i < FFT_SIZE; i++) {
        hann_window[i] = 0.5f * (1.0f - cosf(2.0f * (float)M_PI * i / (FFT_SIZE - 1)));
    }
    return true;
}

static void compute_ranges(int sample_rate) {
    float bin_resolution = (float)sample_rate / FFT_SIZE;

    int min_bin = (int)(MIN_FREQ_HZ / bin_resolution);
    int max_bin = (int)(MAX_FREQ_HZ / bin_resolution);
    if (max_bin > FFT_SIZE / 2) max_bin = FFT_SIZE / 2;
    // Bin 0 is the DC offset and not a sound. It also has no frequency for the tilt.
    if (min_bin < 1) min_bin = 1;

    for (int i = 0; i <= PLAYER_SPECTRUM_LEVELS; i++) {
        float t = powf((float)i / PLAYER_SPECTRUM_LEVELS, FREQ_DISTRIBUTION);
        float freq = MIN_FREQ_HZ * powf(MAX_FREQ_HZ / MIN_FREQ_HZ, t);
        int bin = (int)(freq / bin_resolution);
        if (bin < min_bin) bin = min_bin;
        if (bin > max_bin) bin = max_bin;
        bin_ranges[i] = bin;
    }

    for (int i = 0; i < PLAYER_SPECTRUM_LEVELS; i++) {
        int end_bin = bin_ranges[i + 1] > bin_ranges[i] ? bin_ranges[i + 1] : bin_ranges[i] + 1;
        float center_hz = sqrtf((float)bin_ranges[i] * (float)end_bin) * bin_resolution;
        tilt_db[i] = TILT_DB_PER_OCTAVE * log2f(center_hz / TILT_PIVOT_HZ);
    }

    ranges_rate = sample_rate;
}

// Fills the levels of `analyzed` from `analysis_samples`. Without an FFT, each level is 0.
static void analyze(int sample_rate) {
    if (!allocate_fft()) {
        memset(analyzed.levels, 0, sizeof(analyzed.levels));
        return;
    }
    if (sample_rate <= 0) sample_rate = 48000;
    if (sample_rate != ranges_rate) compute_ranges(sample_rate);

    for (int i = 0; i < FFT_SIZE; i++) {
        float left = analysis_samples[i * 2];
        float right = analysis_samples[i * 2 + 1];
        float mono = (left + right) * 0.5f;
        fft_input[i] = (mono / 32768.0f) * hann_window[i];
    }

    kiss_fftr(fft_cfg, fft_input, fft_output);

    for (int i = 0; i < PLAYER_SPECTRUM_LEVELS; i++) {
        int start_bin = bin_ranges[i];
        int end_bin = bin_ranges[i + 1];
        if (end_bin <= start_bin) end_bin = start_bin + 1;

        float sum = 0.0f;
        int count = 0;
        for (int j = start_bin; j < end_bin && j < FFT_SIZE / 2 + 1; j++) {
            float re = fft_output[j].r;
            float im = fft_output[j].i;
            sum += sqrtf(re * re + im * im);
            count++;
        }
        float avg_mag = (count > 0) ? sum / count : 0.0f;

        float db = 20.0f * log10f(avg_mag / FULL_SCALE_MAGNITUDE + 1e-10f) + tilt_db[i];
        float level = (db - MIN_DB) / (MAX_DB - MIN_DB);
        if (level < 0.0f) level = 0.0f;
        if (level > 1.0f) level = 1.0f;
        analyzed.levels[i] = level;
    }
}

bool Player_getSpectrum(uint32_t last_serial, PlayerSpectrum* spectrum) {
    if (!spectrum) return false;

    pthread_mutex_lock(&frame_mutex);
    bool valid = frame_valid;
    uint32_t serial = frame_serial;
    int rate = frame_rate;
    bool new_frame = valid && serial != analyzed.serial;
    if (new_frame) memcpy(analysis_samples, frame_samples, sizeof(analysis_samples));
    pthread_mutex_unlock(&frame_mutex);

    // The analysis runs outside the lock, thus the audio callback does not wait for it
    if (new_frame) {
        analyze(rate);
        analyzed.serial = serial;
    }

    *spectrum = analyzed;
    return valid && serial != last_serial;
}

void PlayerSpectrum_free(void) {
    if (fft_cfg) {
        kiss_fftr_free(fft_cfg);
        fft_cfg = NULL;
    }
}
