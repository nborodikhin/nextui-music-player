#include "podcast_session.h"

#include <stdio.h>
#include <string.h>

#include "background.h"
#include "module_common.h"
#include "player.h"
#include "podcast.h"

// The interval of the progress save while an episode plays, and of a new search for an episode
// that the store no longer held
#define PROGRESS_SAVE_MS 30000

static bool active = false;
static bool seeking = false;
static unsigned episode_serial = 0;
static char feed_url[PODCAST_MAX_URL];
static char episode_guid[PODCAST_MAX_GUID];
static int duration_sec = 0;
static uint32_t last_progress_save = 0;

// The indexes of the last lookup that found the episode
static int hint_feed_index = -1;
static int hint_episode_index = -1;
// A search that did not find the episode, and its time
static bool search_failed = false;
static uint32_t search_failed_ms = 0;

// Returns: true where the store holds the episode of the session at `feed_index` and
// `episode_index`
static bool is_episode_at(int feed_index, int episode_index) {
    const PodcastFeed* feed = Podcast_getSubscription(feed_index);
    if (!feed || strcmp(feed->feed_url, feed_url) != 0) return false;
    const PodcastEpisode* ep = Podcast_getEpisode(feed_index, episode_index);
    return ep && strcmp(ep->guid, episode_guid) == 0;
}

bool PodcastSession_findEpisode(int* feed_index, int* episode_index) {
    if (!feed_index || !episode_index || !active) return false;
    if (!is_episode_at(hint_feed_index, hint_episode_index)) {
        uint32_t now = SDL_GetTicks();
        if (search_failed && now - search_failed_ms < PROGRESS_SAVE_MS) return false;
        int found_feed = Podcast_findFeedIndex(feed_url);
        int found_episode = found_feed >= 0 ? Podcast_findEpisodeIndex(found_feed, episode_guid) : -1;
        if (found_episode < 0) {
            search_failed = true;
            search_failed_ms = now;
            return false;
        }
        search_failed = false;
        hint_feed_index = found_feed;
        hint_episode_index = found_episode;
    }
    *feed_index = hint_feed_index;
    *episode_index = hint_episode_index;
    return true;
}

// Returns the episode of the session in the cache of the store, or NULL
static PodcastEpisode* find_cached_episode(void) {
    int feed_index;
    int episode_index;
    if (!PodcastSession_findEpisode(&feed_index, &episode_index)) return NULL;
    return Podcast_getEpisode(feed_index, episode_index);
}

// Forgets the episode, and gives the background and the auto sleep back
static void clear_session(void) {
    active = false;
    seeking = false;
    feed_url[0] = '\0';
    episode_guid[0] = '\0';
    duration_sec = 0;
    hint_feed_index = -1;
    hint_episode_index = -1;
    search_failed = false;
    if (Background_getActive() == BG_PODCAST) Background_setActive(BG_NONE);
    ModuleCommon_setAutosleepDisabled(false);
}

PodcastStartResult PodcastSession_start(const char* url, const char* guid) {
    if (!url || !guid) return PODCAST_START_FAILED;
    // Copies, because the stop of the episode that plays can change the strings of the caller
    char new_url[PODCAST_MAX_URL];
    char new_guid[PODCAST_MAX_GUID];
    snprintf(new_url, sizeof(new_url), "%s", url);
    snprintf(new_guid, sizeof(new_guid), "%s", guid);

    // An episode that cannot play leaves the sound that plays as it is
    int feed_index = Podcast_findFeedIndex(new_url);
    int episode_index = feed_index >= 0 ? Podcast_findEpisodeIndex(feed_index, new_guid) : -1;
    PodcastFeed* feed = Podcast_getSubscription(feed_index);
    if (!feed || episode_index < 0 || !Podcast_episodeFileExists(feed, episode_index)) {
        return PODCAST_START_FAILED;
    }
    char path[PODCAST_MAX_URL];
    Podcast_getEpisodeLocalPath(feed, episode_index, path, sizeof(path));

    Background_stopAll();
    // The checks of the file and the stop can read other pages of the episode cache
    PodcastEpisode* ep = Podcast_getEpisode(feed_index, episode_index);
    if (!ep || Player_load(path) != 0) return PODCAST_START_FAILED;

    snprintf(feed_url, sizeof(feed_url), "%s", new_url);
    snprintf(episode_guid, sizeof(episode_guid), "%s", new_guid);
    duration_sec = ep->duration_sec;
    hint_feed_index = feed_index;
    hint_episode_index = episode_index;
    search_failed = false;
    active = true;
    episode_serial++;
    last_progress_save = SDL_GetTicks();
    Background_setActive(BG_PODCAST);
    ModuleCommon_setAutosleepDisabled(true);

    // An episode that plays again is not played until it ends again
    if (ep->progress_sec == -1) {
        ep->progress_sec = 0;
        Podcast_saveProgress(feed_url, episode_guid, 0);
    }
    if (ep->progress_sec > 0) {
        Player_seek(ep->progress_sec * 1000);
        seeking = true;
        return PODCAST_START_SEEKING;
    }
    Player_play();
    return PODCAST_START_PLAYING;
}

// The episode ended on its own: the session stops with no save of the position, because the
// played mark is a progress value that a save writes over
static void end_episode(void) {
    char url[PODCAST_MAX_URL];
    char guid[PODCAST_MAX_GUID];
    snprintf(url, sizeof(url), "%s", feed_url);
    snprintf(guid, sizeof(guid), "%s", episode_guid);
    PodcastEpisode* ep = find_cached_episode();
    if (ep) ep->progress_sec = -1;

    Player_stop();
    clear_session();
    Podcast_markAsPlayed(url, guid);
    Podcast_removeContinueListening(url, guid);
    Podcast_flushProgress();
}

void PodcastSession_tick(void) {
    if (!active) return;
    uint32_t now = SDL_GetTicks();
    if (seeking) {
        if (!Player_resume()) {
            seeking = false;
            last_progress_save = now;
            Player_play();
        }
        return;
    }
    if (Player_getState() == PLAYER_STATE_STOPPED) {
        end_episode();
        return;
    }
    if (now - last_progress_save >= PROGRESS_SAVE_MS) {
        PodcastSession_savePosition();
        last_progress_save = now;
    }
}

void PodcastSession_savePosition(void) {
    // While it seeks, the record holds the position that the seek goes to
    if (!active || seeking) return;
    int position = Player_getPosition();
    if (position <= 0) return;
    int position_sec = position / 1000;
    PodcastEpisode* ep = find_cached_episode();
    if (ep) ep->progress_sec = position_sec;
    Podcast_saveProgress(feed_url, episode_guid, position_sec);
    Podcast_flushProgress();
}

void PodcastSession_stop(void) {
    if (!active) return;
    PodcastSession_savePosition();
    Player_stop();
    clear_session();
}

bool PodcastSession_isActive(void) {
    return active;
}

bool PodcastSession_isSeeking(void) {
    return seeking;
}

unsigned PodcastSession_getEpisodeSerial(void) {
    return episode_serial;
}

const char* PodcastSession_getFeedUrl(void) {
    return active ? feed_url : NULL;
}

const char* PodcastSession_getEpisodeGuid(void) {
    return active ? episode_guid : NULL;
}

int PodcastSession_getDuration(void) {
    if (duration_sec > 0) return duration_sec * 1000;
    return Player_getDuration();
}
