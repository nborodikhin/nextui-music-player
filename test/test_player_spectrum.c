// The spectrum part of the player: the hand-off of a frame of sound from the audio
// callback to the reader, and the levels of the analysis.

#include "test.h"
#include "player.h"
#include <math.h>

#define FFT_SIZE 512
#define FRAME_VALUES (FFT_SIZE * 2)
#define SINE_BIN 11

static int16_t samples[FRAME_VALUES * 2];

static void fill_silence(void) {
    memset(samples, 0, sizeof(samples));
}

// A sine on the center of the bin SINE_BIN of the FFT at `rate`, 30 dB below full scale
static void fill_sine(int rate) {
    float freq = SINE_BIN * (float)rate / FFT_SIZE;
    float amplitude = 32767.0f * powf(10.0f, -30.0f / 20.0f);
    for (int i = 0; i < FRAME_VALUES; i++) {
        int16_t value = (int16_t)lrintf(amplitude * sinf(2.0f * (float)M_PI * freq * i / rate));
        samples[i * 2] = value;
        samples[i * 2 + 1] = value;
    }
}

// The serial of the last frame, as a reader that read it has it
static uint32_t current_serial(void) {
    PlayerSpectrum spectrum;
    Player_getSpectrum(0, &spectrum);
    return spectrum.serial;
}

TEST(a_short_capture_gives_no_frame) {
    fill_silence();
    uint32_t last = current_serial();
    PlayerSpectrum_capture(samples, FRAME_VALUES - 2, 48000);
    PlayerSpectrum spectrum;
    CHECK(!Player_getSpectrum(last, &spectrum));
}

TEST(a_whole_frame_arrives_one_time) {
    fill_silence();
    uint32_t last = current_serial();
    PlayerSpectrum_capture(samples, FRAME_VALUES, 48000);

    PlayerSpectrum spectrum;
    CHECK(Player_getSpectrum(last, &spectrum));
    CHECK(spectrum.serial != last);
    CHECK(spectrum.serial != 0);
    last = spectrum.serial;
    CHECK(!Player_getSpectrum(last, &spectrum));
    CHECK(spectrum.serial == last);
}

TEST(a_short_capture_takes_the_place_of_an_unread_frame) {
    fill_silence();
    uint32_t last = current_serial();
    PlayerSpectrum_capture(samples, FRAME_VALUES, 48000);
    PlayerSpectrum_capture(samples, 100, 48000);
    PlayerSpectrum spectrum;
    CHECK(!Player_getSpectrum(last, &spectrum));
}

TEST(two_readers_each_get_the_frame) {
    fill_silence();
    uint32_t first = current_serial();
    uint32_t second = first;
    PlayerSpectrum_capture(samples, FRAME_VALUES, 48000);

    PlayerSpectrum spectrum;
    CHECK(Player_getSpectrum(first, &spectrum));
    first = spectrum.serial;
    CHECK(Player_getSpectrum(second, &spectrum));
    second = spectrum.serial;
    CHECK(!Player_getSpectrum(first, &spectrum));
    CHECK(!Player_getSpectrum(second, &spectrum));
}

TEST(silence_gives_no_level) {
    fill_silence();
    uint32_t last = current_serial();
    PlayerSpectrum_capture(samples, FRAME_VALUES, 48000);
    PlayerSpectrum spectrum;
    CHECK(Player_getSpectrum(last, &spectrum));
    for (int i = 0; i < PLAYER_SPECTRUM_LEVELS; i++) {
        CHECK(spectrum.levels[i] == 0.0f);
    }
}

// Fills `holds` with the ranges of the levels that hold the bin SINE_BIN at `rate`
static void ranges_with_sine_bin(int rate, bool holds[PLAYER_SPECTRUM_LEVELS]) {
    float resolution = (float)rate / FFT_SIZE;
    int min_bin = (int)(80.0f / resolution);
    int max_bin = (int)(16000.0f / resolution);
    if (min_bin < 1) min_bin = 1;
    if (max_bin > FFT_SIZE / 2) max_bin = FFT_SIZE / 2;

    int edges[PLAYER_SPECTRUM_LEVELS + 1];
    for (int i = 0; i <= PLAYER_SPECTRUM_LEVELS; i++) {
        float t = powf((float)i / PLAYER_SPECTRUM_LEVELS, 0.6f);
        int bin = (int)(80.0f * powf(16000.0f / 80.0f, t) / resolution);
        edges[i] = bin < min_bin ? min_bin : (bin > max_bin ? max_bin : bin);
    }
    for (int i = 0; i < PLAYER_SPECTRUM_LEVELS; i++) {
        int end = edges[i + 1] > edges[i] ? edges[i + 1] : edges[i] + 1;
        holds[i] = edges[i] <= SINE_BIN && SINE_BIN < end;
    }
}

static void check_sine_at(int rate) {
    fill_sine(rate);
    uint32_t last = current_serial();
    PlayerSpectrum_capture(samples, FRAME_VALUES, rate);
    PlayerSpectrum spectrum;
    CHECK(Player_getSpectrum(last, &spectrum));

    float highest = 0.0f;
    for (int i = 0; i < PLAYER_SPECTRUM_LEVELS; i++) {
        if (spectrum.levels[i] > highest) highest = spectrum.levels[i];
    }
    // The sine does not reach the top of the range of the levels
    CHECK(highest > 0.3f);
    CHECK(highest < 1.0f);

    bool holds[PLAYER_SPECTRUM_LEVELS];
    ranges_with_sine_bin(rate, holds);
    for (int i = 0; i < PLAYER_SPECTRUM_LEVELS; i++) {
        if (spectrum.levels[i] == highest) CHECK(holds[i]);
    }
}

TEST(a_sine_is_highest_in_its_range_at_44100) {
    check_sine_at(44100);
}

TEST(a_sine_is_highest_in_its_range_at_48000) {
    check_sine_at(48000);
}

TEST(the_two_rates_put_the_bin_in_other_ranges) {
    // Thus the two tests above fail where the analysis takes the wrong rate
    bool at_44100[PLAYER_SPECTRUM_LEVELS];
    bool at_48000[PLAYER_SPECTRUM_LEVELS];
    ranges_with_sine_bin(44100, at_44100);
    ranges_with_sine_bin(48000, at_48000);
    bool differ = false;
    for (int i = 0; i < PLAYER_SPECTRUM_LEVELS; i++) {
        if (at_44100[i] != at_48000[i]) differ = true;
    }
    CHECK(differ);
}

int main(void) {
    RUN(a_short_capture_gives_no_frame);
    RUN(a_whole_frame_arrives_one_time);
    RUN(a_short_capture_takes_the_place_of_an_unread_frame);
    RUN(two_readers_each_get_the_frame);
    RUN(silence_gives_no_level);
    RUN(a_sine_is_highest_in_its_range_at_44100);
    RUN(a_sine_is_highest_in_its_range_at_48000);
    RUN(the_two_rates_put_the_bin_in_other_ranges);
    PlayerSpectrum_free();
    return test_summary();
}
