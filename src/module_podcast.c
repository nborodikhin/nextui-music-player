#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "defines.h"
#include "api.h"
#include "config.h"
#include "help_screen.h"
#include "module_common.h"
#include "toast.h"
#include "module_podcast.h"
#include "podcast.h"
#include "player.h"
#include "display_helper.h"
#include "ui_podcast.h"
#include "ui_podcast_playing.h"
#include "ui_layers.h"
#include "spectrum.h"
#include "ui_main.h"
#include "ui_utils.h"
#include "background.h"

typedef enum {
    PODCAST_INTERNAL_SEEKING,
    PODCAST_INTERNAL_PLAYING
} PodcastPlayingState;

static int podcast_current_feed_index = -1;
static int podcast_current_episode_index = -1;

// The "Resuming..." message shown for as long as a seek takes. Screen-bound so
// that leaving the module mid-seek cannot carry it onto the next screen.
static ToastToken seek_toast = TOAST_TOKEN_NONE;

// Periodic progress saving
static uint32_t last_progress_save_time = 0;
#define PROGRESS_SAVE_INTERVAL_MS 30000  // 30 seconds

// The seek of a short press of LEFT (back) and RIGHT (forward)
#define PODCAST_SEEK_BACK_MS    10000
#define PODCAST_SEEK_FORWARD_MS 30000

// Screen off state
static bool screen_off = false;

// Announce the position playback is being resumed at.
static void show_seek_toast(int feed_index, int episode_index) {
    PodcastEpisode* ep = Podcast_getEpisode(feed_index, episode_index);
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

// The layers of the playing screen, once for each frame of the loop. A frame
// that redraws the screen paints them after that redraw, thus this one leaves
// them to the render block.
static void refresh_gpu_layers(int* dirty) {
    if (ModuleCommon_isScreenOffHintActive()) return;
    if (PodcastPlaying_frame(*dirty != 0)) *dirty = 1;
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
    PodcastPlaying_leave();
    GFX_clear(screen);
    render_screen_off_hint(screen);
    ModuleCommon_markSurfaceDrawn();
}

static void stop_playing_state(void) {
    Podcast_flushProgress();
    PodcastPlaying_leave();
    Toast_dismiss(seek_toast);
    seek_toast = TOAST_TOKEN_NONE;
    ModuleCommon_setAutosleepDisabled(false);
    // The keys lock the playback only
    ModuleCommon_resetScreenOffHint();
}

static bool handle_episode_end(void) {
    if (Player_getState() != PLAYER_STATE_STOPPED) return false;
    if (screen_off) {
        screen_off = false;
        PLAT_enableBacklight(1);
    }
    ModuleCommon_resetScreenOffHint();

    PodcastFeed* feed = Podcast_getSubscription(podcast_current_feed_index);
    PodcastEpisode* ep = Podcast_getEpisode(podcast_current_feed_index, podcast_current_episode_index);
    char saved_feed_url[PODCAST_MAX_URL] = "";
    char saved_guid[PODCAST_MAX_GUID] = "";
    if (feed && ep) {
        strncpy(saved_feed_url, feed->feed_url, PODCAST_MAX_URL - 1);
        strncpy(saved_guid, ep->guid, PODCAST_MAX_GUID - 1);
    }

    Podcast_stop();

    if (saved_feed_url[0] && saved_guid[0]) {
        Podcast_markAsPlayed(saved_feed_url, saved_guid);
        Podcast_removeContinueListening(saved_feed_url, saved_guid);
    }
    if (ep) ep->progress_sec = -1;

    stop_playing_state();
    return true;
}

ModuleExitReason PodcastModule_runPlaying(DisplayContext* display, int feed_index,
                                          int episode_index, bool seeking) {
    Podcast_init();
    DisplayHelper_addRecreatedCallback(display_recreated);

    PodcastPlayingState state;
    if (feed_index < 0) {
        if (Background_getActive() != BG_PODCAST || !Podcast_isActive()) {
            DisplayHelper_removeRecreatedCallback(display_recreated);
            return MODULE_EXIT_TO_MENU;
        }
        Background_setActive(BG_NONE);
        state = PODCAST_INTERNAL_PLAYING;
    } else {
        podcast_current_feed_index = feed_index;
        podcast_current_episode_index = episode_index;
        ModuleCommon_recordInputTime();
        last_progress_save_time = SDL_GetTicks();
        if (seeking) {
            show_seek_toast(feed_index, episode_index);
            state = PODCAST_INTERNAL_SEEKING;
        } else {
            Player_play();
            state = PODCAST_INTERNAL_PLAYING;
        }
    }

    ModuleExitReason reason = MODULE_EXIT_TO_MENU;
    int dirty = 1;
    int show_setting = 0;

    ScreenTitle_start(false);
    screen_off = false;
    ModuleCommon_resetScreenOffHint();
    ModuleCommon_recordInputTime();
    ModuleCommon_setAutosleepDisabled(true);

    PodcastPlayingState spectrum_state = state;
    if (state == PODCAST_INTERNAL_PLAYING) Spectrum_init();

    while (1) {
        ModuleCommon_frameBegin(true);

        if (state != spectrum_state) {
            if (state == PODCAST_INTERNAL_PLAYING)          Spectrum_init();
            else if (spectrum_state == PODCAST_INTERNAL_PLAYING) Spectrum_quit();
            spectrum_state = state;
        }
        SDL_Surface* const screen = DisplayHelper_getSurface(display);

        // Handle global input (skip if screen off or hint active)
        if (ModuleCommon_stopSignalled()
            || (!screen_off && !ModuleCommon_isScreenOffHintActive())) {
            GlobalInputResult global = ModuleCommon_handleGlobalInput(screen, &show_setting, HELP_PODCAST_PLAYING);
            if (global.should_quit) {
                Spectrum_quit();
                Toast_dismiss(seek_toast);
                seek_toast = TOAST_TOKEN_NONE;
                Podcast_cleanup();
                reason = MODULE_EXIT_QUIT;
                break;
            }
            if (global.input_consumed) {
                if (global.dirty) dirty = 1;
                ModuleCommon_frameEnd(screen);
                continue;
            }
        }

        if (state == PODCAST_INTERNAL_SEEKING) {
            ModuleCommon_setAutosleepDisabled(true);

            if (!Player_resume()) {
                Player_play();
                Toast_dismiss(seek_toast);
                seek_toast = TOAST_TOKEN_NONE;
                ModuleCommon_recordInputTime();
                last_progress_save_time = SDL_GetTicks();
                state = PODCAST_INTERNAL_PLAYING;
                dirty = 1;
            }
            else if (PAD_justPressed(BTN_B)) {
                Podcast_stop();
                stop_playing_state();
                reason = MODULE_EXIT_TO_MENU;
                break;
            }

            dirty = 1;
        }
        else if (state == PODCAST_INTERNAL_PLAYING) {
            ModuleCommon_setAutosleepDisabled(true);

            if (ModuleCommon_isScreenOffHintActive()) {
                handle_hid_events();
                Podcast_update();
                if (handle_episode_end()) {
                    reason = MODULE_EXIT_TO_MENU;
                    break;
                }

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
                Podcast_update();
                if (handle_episode_end()) {
                    reason = MODULE_EXIT_TO_MENU;
                    break;
                }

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
                    if (Player_getState() == PLAYER_STATE_PLAYING) {
                        // Playing — let audio continue in background
                        Podcast_flushProgress();
                        PodcastPlaying_leave();
                        ModuleCommon_resetScreenOffHint();
                        if (Podcast_isActive()) Background_setActive(BG_PODCAST);
                        reason = MODULE_EXIT_TO_MENU;
                        break;
                    } else {
                        // Paused — stop and go back normally
                        Podcast_stop();
                        stop_playing_state();
                        reason = MODULE_EXIT_TO_MENU;
                        break;
                    }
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

                Podcast_update();
                refresh_gpu_layers(&dirty);

                // Periodic progress saving (every 30 seconds)
                {
                    uint32_t now = SDL_GetTicks();
                    if (Podcast_isActive() && now - last_progress_save_time >= PROGRESS_SAVE_INTERVAL_MS) {
                        PodcastFeed* feed = Podcast_getSubscription(podcast_current_feed_index);
                        if (feed) {
                            PodcastEpisode* ep = Podcast_getEpisode(podcast_current_feed_index, podcast_current_episode_index);
                            if (ep) {
                                int position = Player_getPosition();
                                if (position > 0) {
                                    ep->progress_sec = position / 1000;
                                    Podcast_saveProgress(feed->feed_url, ep->guid, ep->progress_sec);
                                    Podcast_flushProgress();
                                }
                            }
                        }
                        last_progress_save_time = now;
                    }
                }

                // Detect episode end (player stopped naturally)
                if (handle_episode_end()) {
                    reason = MODULE_EXIT_TO_MENU;
                    break;
                }

                // Auto screen-off
                if (Podcast_isActive() && ModuleCommon_checkAutoScreenOffTimeout()) {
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
                render_podcast_playing(screen, show_setting, podcast_current_feed_index, podcast_current_episode_index);
                PodcastPlaying_paintLayers();
            }

            ModuleCommon_markSurfaceDrawn();
            dirty = 0;
        }
        ScreenTitle_frameEnd(&dirty, false);
        ModuleCommon_frameEnd(screen);
    }

    Spectrum_quit();
    DisplayHelper_removeRecreatedCallback(display_recreated);
    return reason;
}

// Check if podcast module is active (playing)
bool PodcastModule_isActive(void) {
    return Podcast_isActive();
}

// Background tick: detect episode end and save progress while in menu
void PodcastModule_backgroundTick(void) {
    Podcast_update();

    // Periodic progress saving
    uint32_t now = SDL_GetTicks();
    if (Podcast_isActive() && now - last_progress_save_time >= PROGRESS_SAVE_INTERVAL_MS) {
        PodcastFeed* feed = Podcast_getSubscription(podcast_current_feed_index);
        if (feed) {
            PodcastEpisode* ep = Podcast_getEpisode(podcast_current_feed_index, podcast_current_episode_index);
            if (ep) {
                int position = Player_getPosition();
                if (position > 0) {
                    ep->progress_sec = position / 1000;
                    Podcast_saveProgress(feed->feed_url, ep->guid, ep->progress_sec);
                    Podcast_flushProgress();
                }
            }
        }
        last_progress_save_time = now;
    }

    // Detect episode end
    if (Player_getState() == PLAYER_STATE_STOPPED) {
        PodcastFeed* feed = Podcast_getSubscription(podcast_current_feed_index);
        PodcastEpisode* ep = Podcast_getEpisode(podcast_current_feed_index, podcast_current_episode_index);
        char saved_feed_url[PODCAST_MAX_URL] = "";
        char saved_guid[PODCAST_MAX_GUID] = "";
        if (feed && ep) {
            strncpy(saved_feed_url, feed->feed_url, PODCAST_MAX_URL - 1);
            strncpy(saved_guid, ep->guid, PODCAST_MAX_GUID - 1);
        }

        Podcast_stop();

        if (saved_feed_url[0] && saved_guid[0]) {
            Podcast_markAsPlayed(saved_feed_url, saved_guid);
            Podcast_removeContinueListening(saved_feed_url, saved_guid);
        }
        if (ep) ep->progress_sec = -1;

        Background_setActive(BG_NONE);
        ModuleCommon_setAutosleepDisabled(false);
    }
}
