#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <SDL2/SDL_image.h>
#include "defines.h"
#include "api.h"
#include "config.h"
#include "help_screen.h"
#include "module_common.h"
#include "toast.h"
#include "module_podcast.h"
#include "podcast.h"
#include "podcast_session.h"
#include "player.h"
#include "display_helper.h"
#include "ui_podcast.h"
#include "ui_podcast_playing.h"
#include "ui_album_art.h"
#include "ui_layers.h"
#include "seek_scan.h"
#include "spectrum.h"
#include "ui_main.h"
#include "ui_utils.h"
#include "wget_fetch.h"

// The "Resuming..." message shown for as long as a seek takes. Screen-bound so
// that leaving the module mid-seek cannot carry it onto the next screen.
static ToastToken seek_toast = TOAST_TOKEN_NONE;

// The seek of a short press of LEFT (back) and RIGHT (forward)
#define PODCAST_SEEK_BACK_MS    10000
#define PODCAST_SEEK_FORWARD_MS 30000

// Screen off state
static bool screen_off = false;

// Announce the position playback is being resumed at.
static void show_seek_toast(void) {
    int feed_index;
    int episode_index;
    PodcastEpisode* ep = PodcastSession_findEpisode(&feed_index, &episode_index)
                       ? Podcast_getEpisode(feed_index, episode_index) : NULL;
    char msg[64];
    if (ep && ep->progress_sec > 0) {
        char position[16];
        Podcast_formatDuration(position, ep->progress_sec);
        snprintf(msg, sizeof(msg), "Resuming at %s...", position);
    } else {
        snprintf(msg, sizeof(msg), "Resuming...");
    }
    seek_toast = Toast_showScreenBound(msg, TOAST_DURATION_FOREVER);
}

static void dismiss_seek_toast(void) {
    Toast_dismiss(seek_toast);
    seek_toast = TOAST_TOKEN_NONE;
}

// Handle USB/Bluetooth media button events
static void handle_hid_events(void) {
    USBHIDEvent hid_event;
    while ((hid_event = Player_pollUSBHID()) != USB_HID_EVENT_NONE) {
        if (hid_event == USB_HID_EVENT_PLAY_PAUSE) {
            if (Player_getState() == PLAYER_STATE_PAUSED) Player_play();
            else Player_pause();
        } else {
            ModuleCommon_handleHIDVolume(hid_event);
        }
    }
}

// What the screen shows, as the last collect gave it
static PodcastPlayingData screen_data;

// The artwork of the feed of the screen, and the URL that it came from
static SDL_Surface* podcast_artwork = NULL;
static char podcast_artwork_url[512] = {0};

// Fetch podcast artwork from URL (cached in podcast folder)
// feed_id: the podcast's feed_id for storing artwork in its folder
static void podcast_fetch_artwork(const char* artwork_url, const char* feed_id) {
    if (!artwork_url || !artwork_url[0] || !feed_id || !feed_id[0]) return;

    // Already have this artwork
    if (strcmp(podcast_artwork_url, artwork_url) == 0 && podcast_artwork) return;

    // Clear old artwork and invalidate album art background cache
    if (podcast_artwork) {
        SDL_FreeSurface(podcast_artwork);
        podcast_artwork = NULL;
        cleanup_album_art_background();
    }
    strncpy(podcast_artwork_url, artwork_url, sizeof(podcast_artwork_url) - 1);

    // Build cache path: <podcast_data_dir>/<feed_id>/artwork.jpg
    char feed_dir[512];
    Podcast_getFeedDataPath(feed_id, feed_dir, sizeof(feed_dir));

    char cache_path[768];
    snprintf(cache_path, sizeof(cache_path), "%s/artwork.jpg", feed_dir);

    // Try to load from cache first
    FILE* f = fopen(cache_path, "rb");
    if (f) {
        fseek(f, 0, SEEK_END);
        long size = ftell(f);
        fseek(f, 0, SEEK_SET);

        if (size > 0 && size < PODCAST_ARTWORK_MAX_SIZE) {
            uint8_t* data = (uint8_t*)malloc(size);
            if (data && fread(data, 1, size, f) == (size_t)size) {
                if (Podcast_imageIsComplete(data, size)) {
                    SDL_RWops* rw = SDL_RWFromConstMem(data, size);
                    if (rw) {
                        SDL_Surface* loaded = IMG_Load_RW(rw, 1);
                        podcast_artwork = Podcast_surfaceToArgb8888(loaded);
                    }
                }
            }
            free(data);
        }
        fclose(f);
        if (podcast_artwork) return;
        // Cached file is corrupt/incomplete — delete it so we re-fetch
        remove(cache_path);
    }

    // Fetch from network using static buffer
    static uint8_t artwork_buffer[PODCAST_ARTWORK_MAX_SIZE];
    int size = wget_fetch_bytes(artwork_url, artwork_buffer, PODCAST_ARTWORK_MAX_SIZE);

    if (size > 0 && Podcast_imageIsComplete(artwork_buffer, size)) {
        // Save to podcast folder (directory should already exist from subscription)
        f = fopen(cache_path, "wb");
        if (f) {
            fwrite(artwork_buffer, 1, size, f);
            fclose(f);
        }

        // Load as SDL surface and convert to ARGB8888 for proper scaling
        SDL_RWops* rw = SDL_RWFromConstMem(artwork_buffer, size);
        if (rw) {
            SDL_Surface* loaded = IMG_Load_RW(rw, 1);
            podcast_artwork = Podcast_surfaceToArgb8888(loaded);
        }
    }
}

// Frees the artwork, thus the next load reads it again
static void free_artwork(void) {
    if (podcast_artwork) {
        // The background keeps a cache by the address of its source
        cleanup_album_art_background();
        SDL_FreeSurface(podcast_artwork);
        podcast_artwork = NULL;
    }
    podcast_artwork_url[0] = '\0';
}

// Loads the artwork of the feed of the screen where its URL changed. A load that
// failed runs again at the next call.
static void load_artwork(void) {
    PodcastFeed* feed = Podcast_getSubscription(Podcast_findFeedIndex(PodcastSession_getFeedUrl()));
    if (feed && feed->artwork_url[0] && feed->feed_id[0]) {
        podcast_fetch_artwork(feed->artwork_url, feed->feed_id);
    } else {
        free_artwork();
    }
}

// The interval at which the module checks for an ended download, and looks up
// again an episode that was not found
#define COUNTER_REFRESH_MS 2000

// The episode that plays. The module keeps a copy of its text, because the text
// of an episode points into the cache of the episode pages, and a read of another
// episode can change that cache. The copy stays after the screen closes, thus the
// screen shows the text also after a refresh removed the episode from its feed.
typedef struct {
    unsigned serial;
    int      feed_index;
    int      episode_index;
    bool     valid;
    int      item_number;
    int      item_count;
    uint32_t counter_read_ms;
    int      downloads_ended;
    bool     downloading;
    char     feed_title[PODCAST_MAX_TITLE];
    char     title[PODCAST_MAX_TITLE];
    char     description[PODCAST_MAX_DESCRIPTION];
} CurrentEpisode;

static CurrentEpisode current_episode = {
    .serial        = 0,
    .feed_index    = -1,
    .episode_index = -1,
};

// Returns the count of downloads that completed or failed in the current run of
// the download queue
static int count_ended_downloads(void) {
    const PodcastDownloadProgress* progress = Podcast_getDownloadProgress();
    return progress->completed_count + progress->failed_count;
}

// Reads the position of the episode among the downloaded episodes of `feed`, or
// among all episodes where it is not downloaded. The read checks the file of each
// episode of the feed, thus it is slow for a large feed.
// Returns: true where the counter changed
static bool read_counter(CurrentEpisode* episode, const PodcastFeed* feed) {
    episode->downloads_ended = count_ended_downloads();
    episode->downloading = Podcast_isDownloading();
    int total = Podcast_countDownloadedEpisodes(episode->feed_index);
    int index = Podcast_getDownloadedEpisodeIndex(episode->feed_index, episode->episode_index);
    int number = episode->episode_index + 1;
    int count = feed->episode_count;
    if (index >= 0 && total > 0) {
        number = index + 1;
        count = total;
    }
    bool changed = number != episode->item_number || count != episode->item_count;
    episode->item_number = number;
    episode->item_count = count;
    return changed;
}

// Makes `current_episode` hold the episode that plays. The text is read once for each
// episode. The counter is read again when the place of the episode in its feed
// changes, and when a download ends or the download queue stops, because a partial
// file of a download counts as a downloaded episode. An episode that was not found
// is looked up again after `COUNTER_REFRESH_MS`, because a refresh of the feed can
// make it readable again.
// Returns: true where the episode or its counter changed
static bool update_episode(void) {
    CurrentEpisode* episode = &current_episode;
    uint32_t now = SDL_GetTicks();
    unsigned serial = PodcastSession_getEpisodeSerial();
    bool same_episode = episode->serial == serial;
    if (same_episode && now - episode->counter_read_ms < COUNTER_REFRESH_MS) return false;
    episode->counter_read_ms = now;

    int feed_index = -1;
    int episode_index = -1;
    PodcastFeed* feed = PodcastSession_findEpisode(&feed_index, &episode_index)
                      ? Podcast_getSubscription(feed_index) : NULL;

    if (same_episode && episode->valid) {
        if (!feed) return false;
        bool moved = feed_index != episode->feed_index || episode_index != episode->episode_index;
        if (!moved && count_ended_downloads() == episode->downloads_ended &&
            Podcast_isDownloading() == episode->downloading) {
            return false;
        }
        episode->feed_index = feed_index;
        episode->episode_index = episode_index;
        return read_counter(episode, feed);
    }

    episode->serial = serial;
    episode->valid = false;
    if (!feed) return !same_episode;
    episode->feed_index = feed_index;
    episode->episode_index = episode_index;

    // The counter comes first, because it can load other pages of the episode cache
    read_counter(episode, feed);
    PodcastEpisode* ep = Podcast_getEpisode(feed_index, episode_index);
    if (ep) {
        episode->valid = true;
        snprintf(episode->feed_title, sizeof(episode->feed_title), "%s", feed->title);
        snprintf(episode->title, sizeof(episode->title), "%s", ep->title);
        snprintf(episode->description, sizeof(episode->description), "%s", ep->description);
    }
    // A lookup that fails again leaves the screen as it is
    return !same_episode || episode->valid;
}

// Fills `data` with what the screen shows now.
// Returns: true where the episode or its counter changed since the last collect
static bool collect(PodcastPlayingData* data) {
    bool changed = update_episode();
    const CurrentEpisode* episode = &current_episode;

    data->episode_valid  = episode->valid;
    data->item_number    = episode->item_number;
    data->item_count     = episode->item_count;
    data->art            = podcast_artwork;
    data->feed_title     = episode->feed_title;
    data->title          = episode->title;
    data->description    = episode->description;
    data->playback_speed = Player_getPlaybackSpeed();
    data->playing        = Player_getState() == PLAYER_STATE_PLAYING;
    data->position_ms    = SeekScan_displayPosition(SeekScan_shared(), Player_getPosition());
    data->duration_ms    = PodcastSession_getDuration();
    Spectrum_collect(&data->spectrum);
    return changed;
}

// Leaves the playing screen: clears its layers and frees what the module keeps for it
static void leave_screen(void) {
    PodcastPlaying_leave();
    free_artwork();
}

// The layers of the playing screen, once for each frame of the loop. A frame
// that redraws the screen paints them after that redraw, thus this one leaves
// them to the render block.
static void refresh_gpu_layers(int* dirty) {
    if (ModuleCommon_isScreenOffHintActive()) return;
    if (collect(&screen_data)) *dirty = 1;
    if (PodcastPlaying_frame(&screen_data, *dirty != 0)) *dirty = 1;
}

// A display recreate drops every GPU layer. The next frame paints each one
// again, whatever the caches of the screen say.
static void display_recreated(void) {
    PodcastPlaying_invalidate();
    // A new display is on and has no content
    screen_off = false;
}

// The screen goes dark after the hint, thus its layers go now and the hint
// takes the surface. The frame presents at the end of the pass.
static void clear_and_show_screen_off_hint(SDL_Surface *screen) {
    leave_screen();
    GFX_clear(screen);
    render_screen_off_hint(screen);
    ModuleCommon_markSurfaceDrawn();
}

// Closes the screen at the end of its loop
static ModuleExitReason close_screen(ModuleExitReason reason) {
    leave_screen();
    dismiss_seek_toast();
    // The keys lock the playback only
    ModuleCommon_resetScreenOffHint();
    Spectrum_quit();
    DisplayHelper_removeRecreatedCallback(display_recreated);
    return reason;
}

ModuleExitReason PodcastModule_runPlaying(DisplayContext* display) {
    if (!display || !PodcastSession_isActive()) return MODULE_EXIT_TO_MENU;
    Podcast_init();
    DisplayHelper_addRecreatedCallback(display_recreated);
    if (PodcastSession_isSeeking()) show_seek_toast();

    int dirty = 1;
    int show_setting = 0;

    ScreenTitle_start(false);
    screen_off = false;
    ModuleCommon_resetScreenOffHint();
    ModuleCommon_recordInputTime();
    ModuleCommon_setAutosleepDisabled(true);

    bool spectrum_on = false;

    while (1) {
        ModuleCommon_frameBegin(true);

        // The episode ended or stopped in the tick of the frame start
        if (!PodcastSession_isActive()) {
            if (screen_off) {
                screen_off = false;
                PLAT_enableBacklight(1);
            }
            return close_screen(MODULE_EXIT_TO_MENU);
        }

        bool seeking = PodcastSession_isSeeking();
        if (spectrum_on == seeking) {
            if (seeking) Spectrum_quit();
            else         Spectrum_init();
            spectrum_on = !seeking;
        }
        SDL_Surface* const screen = DisplayHelper_getSurface(display);

        // Handle global input (skip if screen off or hint active)
        if (ModuleCommon_stopSignalled()
            || (!screen_off && !ModuleCommon_isScreenOffHintActive())) {
            GlobalInputResult global = ModuleCommon_handleGlobalInput(screen, &show_setting, HELP_PODCAST_PLAYING);
            if (global.should_quit) {
                PodcastSession_stop();
                Podcast_cleanup();
                return close_screen(MODULE_EXIT_QUIT);
            }
            if (global.input_consumed) {
                if (global.dirty) dirty = 1;
                ModuleCommon_frameEnd(screen);
                continue;
            }
        }

        if (seeking) {
            ModuleCommon_setAutosleepDisabled(true);
            if (PAD_justPressed(BTN_B)) {
                PodcastSession_stop();
                return close_screen(MODULE_EXIT_TO_MENU);
            }
            dirty = 1;
        }
        else {
            ModuleCommon_setAutosleepDisabled(true);
            if (seek_toast != TOAST_TOKEN_NONE) {
                dismiss_seek_toast();
                ModuleCommon_recordInputTime();
                dirty = 1;
            }

            if (ModuleCommon_isScreenOffHintActive()) {
                handle_hid_events();

                if (PAD_isPressed(BTN_SELECT) && PAD_isPressed(BTN_A)) {
                    ModuleCommon_resetScreenOffHint();
                    ModuleCommon_recordInputTime();
                    dirty = 1;
                    continue;
                } else {
                    if (PAD_anyPressed()) {
                        ModuleCommon_startScreenOffHint();
                    }
                    if (ModuleCommon_processScreenOffHintTimeout()) {
                        screen_off = true;
                        GFX_clear(screen);
                        ModuleCommon_markSurfaceDrawn();
                    }
                    ModuleCommon_frameEnd(screen);
                    continue;
                }
            }
            else if (screen_off) {
                handle_hid_events();

                if (PAD_anyPressed()) {
                    screen_off = false;
                    PLAT_enableBacklight(1);
                    ModuleCommon_startScreenOffHint();
                    GFX_clear(screen);
                    render_screen_off_hint(screen);
                    ModuleCommon_markSurfaceDrawn();
                }
                ModuleCommon_frameEnd(screen);
                continue;
            }
            else {
                bool key_locked = ModuleCommon_isKeyLocked();
                if (!key_locked && ModuleCommon_updateSeekScan(PODCAST_SEEK_BACK_MS, PODCAST_SEEK_FORWARD_MS)) {
                    dirty = 1;
                }

                if (key_locked) {
                    // the screen draws, and the keys do nothing
                }
                else if (PAD_justPressed(BTN_A)) {
                    if (Player_getState() == PLAYER_STATE_PAUSED) Player_play();
                    else Player_pause();
                    ModuleCommon_recordInputTime();
                    dirty = 1;
                }
                else if (PAD_justPressed(BTN_L3) || PAD_justPressed(BTN_L2)) {
                    Spectrum_cycleNext();
                    ModuleCommon_recordInputTime();
                    dirty = 1;
                }
                else if (PAD_justPressed(BTN_B)) {
                    // A paused episode stops. One that plays continues in the background.
                    if (Player_getState() != PLAYER_STATE_PLAYING) PodcastSession_stop();
                    return close_screen(MODULE_EXIT_TO_MENU);
                }
                else if (PAD_tappedSelect(SDL_GetTicks())) {
                    ModuleCommon_startScreenOffHint();
                    if (!ModuleCommon_shouldDrawContentWhileLocked()) {
                        clear_and_show_screen_off_hint(screen);
                        ModuleCommon_frameEnd(screen);
                        continue;
                    }
                }
                else if (PAD_justPressed(BTN_UP)) {
                    float speed = Player_getPlaybackSpeed();
                    speed += 0.25f;
                    if (speed > 2.0f) speed = 2.0f;
                    Player_setPlaybackSpeed(speed);
                    char msg[32];
                    snprintf(msg, sizeof(msg), "Speed: %.2gx", speed);
                    Toast_show(msg, TOAST_DURATION);
                    ModuleCommon_recordInputTime();
                    dirty = 1;
                }
                else if (PAD_justPressed(BTN_DOWN)) {
                    float speed = Player_getPlaybackSpeed();
                    speed -= 0.25f;
                    if (speed < 0.5f) speed = 0.5f;
                    Player_setPlaybackSpeed(speed);
                    char msg[32];
                    snprintf(msg, sizeof(msg), "Speed: %.2gx", speed);
                    Toast_show(msg, TOAST_DURATION);
                    ModuleCommon_recordInputTime();
                    dirty = 1;
                }

                refresh_gpu_layers(&dirty);

                // Auto screen-off
                if (ModuleCommon_checkAutoScreenOffTimeout()) {
                    clear_and_show_screen_off_hint(screen);
                    ModuleCommon_frameEnd(screen);
                    continue;
                }
            }
        }

        if (!screen_off && !ModuleCommon_isScreenOffHintActive()) {
            ModuleCommon_PWR_update(&dirty, &show_setting);
        }

        if (dirty && !screen_off) {
            if (ModuleCommon_isScreenOffHintActive()) {
                GFX_clear(screen);
                render_screen_off_hint(screen);
            } else {
                load_artwork();
                collect(&screen_data);
                PodcastPlaying_render(screen, show_setting, &screen_data);
                PodcastPlaying_paintLayers(&screen_data);
            }

            ModuleCommon_markSurfaceDrawn();
            dirty = 0;
        }
        ScreenTitle_frameEnd(&dirty, false);
        ModuleCommon_frameEnd(screen);
    }
}
