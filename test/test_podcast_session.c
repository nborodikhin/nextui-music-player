#include "test.h"

#include <stdio.h>
#include <string.h>

#include "background.h"
#include "module_common.h"
#include "player.h"
#include "podcast.h"
#include "podcast_session.h"

// A store of feeds whose episode arrays stand in for the episode cache, and a record of the
// progress values that the session writes

#define MAX_FEEDS 3
#define MAX_EPISODES 8
#define MAX_RECORDS 16

static PodcastFeed feeds[MAX_FEEDS];
static PodcastEpisode episodes[MAX_FEEDS][MAX_EPISODES];
static int feed_count = 0;

typedef struct {
    char feed_url[PODCAST_MAX_URL];
    char guid[PODCAST_MAX_GUID];
    int  value;
    int  writes;
} Record;
static Record records[MAX_RECORDS];
static int record_count = 0;
static int removed_continue = 0;
static char removed_guid[PODCAST_MAX_GUID];

static int get_episode_calls = 0;
static int find_episode_calls = 0;

static uint32_t now_ms = 1000;
static PlayerState player_state = PLAYER_STATE_STOPPED;
static int player_position = 0;
static bool player_seeking = false;
static int player_stop_calls = 0;
static int player_play_calls = 0;
static BackgroundPlayerType active_bg = BG_NONE;
// The guid of an episode that the store holds with no downloaded file
static const char* missing_file_guid = NULL;

Uint32 SDL_GetTicks(void) { return now_ms; }

PodcastFeed* Podcast_getSubscription(int index) {
    return index >= 0 && index < feed_count ? &feeds[index] : NULL;
}
PodcastEpisode* Podcast_getEpisode(int feed_index, int episode_index) {
    get_episode_calls++;
    PodcastFeed* feed = Podcast_getSubscription(feed_index);
    if (!feed || episode_index < 0 || episode_index >= feed->episode_count) return NULL;
    return &episodes[feed_index][episode_index];
}
int Podcast_findFeedIndex(const char* feed_url) {
    for (int i = 0; i < feed_count; i++) {
        if (strcmp(feeds[i].feed_url, feed_url) == 0) return i;
    }
    return -1;
}
int Podcast_findEpisodeIndex(int feed_index, const char* guid) {
    find_episode_calls++;
    PodcastFeed* feed = Podcast_getSubscription(feed_index);
    for (int i = 0; feed && i < feed->episode_count; i++) {
        if (strcmp(episodes[feed_index][i].guid, guid) == 0) return i;
    }
    return -1;
}
bool Podcast_episodeFileExists(PodcastFeed* feed, int episode_index) {
    if (episode_index < 0) return false;
    const PodcastEpisode* ep = &episodes[feed - feeds][episode_index];
    return !missing_file_guid || strcmp(ep->guid, missing_file_guid) != 0;
}
void Podcast_getEpisodeLocalPath(PodcastFeed* feed, int episode_index, char* buf, int buf_size) {
    snprintf(buf, (size_t)buf_size, "%s/%d", feed->feed_id, episode_index);
}

static Record* find_record(const char* feed_url, const char* guid) {
    for (int i = 0; i < record_count; i++) {
        if (strcmp(records[i].feed_url, feed_url) == 0 && strcmp(records[i].guid, guid) == 0) {
            return &records[i];
        }
    }
    return NULL;
}
void Podcast_saveProgress(const char* feed_url, const char* guid, int position_sec) {
    Record* r = find_record(feed_url, guid);
    if (!r) {
        r = &records[record_count++];
        snprintf(r->feed_url, sizeof(r->feed_url), "%s", feed_url);
        snprintf(r->guid, sizeof(r->guid), "%s", guid);
    }
    r->value = position_sec;
    r->writes++;
}
void Podcast_markAsPlayed(const char* feed_url, const char* guid) { Podcast_saveProgress(feed_url, guid, -1); }
void Podcast_flushProgress(void) {}
void Podcast_removeContinueListening(const char* feed_url, const char* guid) {
    (void)feed_url;
    removed_continue++;
    snprintf(removed_guid, sizeof(removed_guid), "%s", guid);
}

int Player_load(const char* path) { return path ? 0 : -1; }
void Player_seek(int position_ms) {
    player_position = position_ms;
    player_seeking = true;
}
int Player_play(void) {
    player_play_calls++;
    player_state = PLAYER_STATE_PLAYING;
    return 0;
}
void Player_stop(void) {
    player_stop_calls++;
    player_state = PLAYER_STATE_STOPPED;
}
PlayerState Player_getState(void) { return player_state; }
int Player_getPosition(void) { return player_position; }
int Player_getDuration(void) { return 0; }
bool Player_resume(void) { return player_seeking; }

void Background_stopAll(void) {
    if (active_bg == BG_PODCAST) PodcastSession_stop();
    active_bg = BG_NONE;
}
BackgroundPlayerType Background_getActive(void) { return active_bg; }
void Background_setActive(BackgroundPlayerType type) { active_bg = type; }
void ModuleCommon_setAutosleepDisabled(bool disabled) { (void)disabled; }

static const char* const kUrl0 = "https://example.com/0.xml";
static const char* const kUrl1 = "https://example.com/1.xml";

static void set_feed(int index, const char* url, const char* const* guids, int count) {
    PodcastFeed* feed = &feeds[index];
    memset(feed, 0, sizeof(*feed));
    snprintf(feed->feed_url, sizeof(feed->feed_url), "%s", url);
    snprintf(feed->feed_id, sizeof(feed->feed_id), "feed%d", index);
    feed->episode_count = count;
    for (int i = 0; i < count; i++) {
        memset(&episodes[index][i], 0, sizeof(PodcastEpisode));
        snprintf(episodes[index][i].guid, PODCAST_MAX_GUID, "%s", guids[i]);
    }
}

// The cache keeps the progress values of the episodes after a change of the list
static void refresh_feed(int index, const char* const* guids, int count) {
    PodcastEpisode old[MAX_EPISODES];
    int old_count = feeds[index].episode_count;
    char url[PODCAST_MAX_URL];
    memcpy(old, episodes[index], sizeof(old));
    snprintf(url, sizeof(url), "%s", feeds[index].feed_url);
    set_feed(index, url, guids, count);
    for (int i = 0; i < count; i++) {
        for (int j = 0; j < old_count; j++) {
            if (strcmp(old[j].guid, guids[i]) == 0) episodes[index][i] = old[j];
        }
    }
}

static void reset(void) {
    PodcastSession_stop();
    static const char* const guids0[] = {"a", "b", "c"};
    static const char* const guids1[] = {"p", "q"};
    feed_count = 2;
    set_feed(0, kUrl0, guids0, 3);
    set_feed(1, kUrl1, guids1, 2);
    record_count = 0;
    removed_continue = 0;
    removed_guid[0] = '\0';
    get_episode_calls = 0;
    find_episode_calls = 0;
    now_ms += 100000;
    player_state = PLAYER_STATE_STOPPED;
    player_position = 0;
    player_seeking = false;
    player_stop_calls = 0;
    player_play_calls = 0;
    active_bg = BG_NONE;
    missing_file_guid = NULL;
}

static int writes_of(const char* url, const char* guid) {
    const Record* r = find_record(url, guid);
    return r ? r->writes : 0;
}

static int value_of(const char* url, const char* guid) {
    const Record* r = find_record(url, guid);
    return r ? r->value : 0;
}

static void play_for(int seconds) {
    player_position += seconds * 1000;
    now_ms += (uint32_t)seconds * 1000;
    PodcastSession_tick();
}

TEST(progress_save_after_a_refresh_writes_the_episode_of_the_session) {
    reset();
    CHECK_EQ_INT(PodcastSession_start(kUrl0, "b"), PODCAST_START_PLAYING);
    static const char* const refreshed[] = {"x", "y", "a", "b", "c"};
    refresh_feed(0, refreshed, 5);

    play_for(31);

    CHECK_EQ_INT(value_of(kUrl0, "b"), 31);
    CHECK_EQ_INT(episodes[0][3].progress_sec, 31);
    CHECK_EQ_INT(writes_of(kUrl0, "x") + writes_of(kUrl0, "y") + writes_of(kUrl0, "a"), 0);
    CHECK_EQ_INT(episodes[0][1].progress_sec, 0);
}

TEST(end_after_a_refresh_marks_the_episode_of_the_session_only) {
    reset();
    PodcastSession_start(kUrl0, "b");
    static const char* const refreshed[] = {"x", "y", "a", "b", "c"};
    refresh_feed(0, refreshed, 5);
    player_position = 5000;
    player_state = PLAYER_STATE_STOPPED;

    PodcastSession_tick();

    CHECK(!PodcastSession_isActive());
    CHECK_EQ_INT(value_of(kUrl0, "b"), -1);
    CHECK_EQ_INT(episodes[0][3].progress_sec, -1);
    CHECK_EQ_INT(episodes[0][1].progress_sec, 0);
    CHECK_EQ_INT(writes_of(kUrl0, "y"), 0);
    CHECK_EQ_INT(removed_continue, 1);
    CHECK(strcmp(removed_guid, "b") == 0);
    CHECK_EQ_INT(active_bg, BG_NONE);
}

TEST(unsubscribe_of_an_earlier_feed_keeps_the_episode) {
    reset();
    PodcastSession_start(kUrl1, "q");
    feeds[0] = feeds[1];
    memcpy(episodes[0], episodes[1], sizeof(episodes[0]));
    feed_count = 1;

    int feed_index = -1;
    int episode_index = -1;
    CHECK(PodcastSession_findEpisode(&feed_index, &episode_index));
    CHECK_EQ_INT(feed_index, 0);
    CHECK_EQ_INT(episode_index, 1);
}

TEST(hint_check_reads_one_episode_where_the_list_did_not_change) {
    reset();
    PodcastSession_start(kUrl0, "c");
    get_episode_calls = 0;
    find_episode_calls = 0;

    int feed_index;
    int episode_index;
    CHECK(PodcastSession_findEpisode(&feed_index, &episode_index));
    CHECK(PodcastSession_findEpisode(&feed_index, &episode_index));

    CHECK_EQ_INT(find_episode_calls, 0);
    CHECK_EQ_INT(get_episode_calls, 2);
    CHECK_EQ_INT(episode_index, 2);
}

TEST(lookup_of_a_removed_episode_searches_once_in_each_interval) {
    reset();
    PodcastSession_start(kUrl0, "b");
    static const char* const refreshed[] = {"x", "a", "c"};
    refresh_feed(0, refreshed, 3);
    find_episode_calls = 0;

    int feed_index;
    int episode_index;
    CHECK(!PodcastSession_findEpisode(&feed_index, &episode_index));
    CHECK(!PodcastSession_findEpisode(&feed_index, &episode_index));
    CHECK_EQ_INT(find_episode_calls, 1);

    now_ms += 30001;
    CHECK(!PodcastSession_findEpisode(&feed_index, &episode_index));
    CHECK_EQ_INT(find_episode_calls, 2);
}

TEST(records_of_a_removed_episode_go_to_that_episode) {
    reset();
    PodcastSession_start(kUrl0, "b");
    static const char* const refreshed[] = {"x", "a", "c"};
    refresh_feed(0, refreshed, 3);

    play_for(31);
    CHECK_EQ_INT(value_of(kUrl0, "b"), 31);

    player_position += 4000;
    PodcastSession_stop();
    CHECK_EQ_INT(value_of(kUrl0, "b"), 35);

    PodcastSession_start(kUrl0, "a");
    episodes[0][1].guid[0] = '\0';
    player_position = 9000;
    player_state = PLAYER_STATE_STOPPED;
    PodcastSession_tick();
    CHECK_EQ_INT(value_of(kUrl0, "a"), -1);
    CHECK_EQ_INT(writes_of(kUrl0, "x") + writes_of(kUrl0, "c"), 0);
    for (int i = 0; i < 3; i++) CHECK(episodes[0][i].progress_sec != -1);
}

TEST(stop_with_no_episode_leaves_the_player_and_the_background) {
    reset();
    active_bg = BG_MUSIC;
    player_state = PLAYER_STATE_PLAYING;

    PodcastSession_stop();

    CHECK_EQ_INT(player_stop_calls, 0);
    CHECK_EQ_INT(active_bg, BG_MUSIC);
    CHECK_EQ_INT(player_state, PLAYER_STATE_PLAYING);
}

TEST(session_is_active_while_it_seeks_and_while_it_pauses) {
    reset();
    episodes[0][0].progress_sec = 100;
    CHECK_EQ_INT(PodcastSession_start(kUrl0, "a"), PODCAST_START_SEEKING);
    CHECK(PodcastSession_isActive());
    CHECK(PodcastSession_isSeeking());
    CHECK_EQ_INT(active_bg, BG_PODCAST);

    // The player stops until the seek ends
    PodcastSession_tick();
    CHECK(PodcastSession_isActive());
    CHECK_EQ_INT(player_play_calls, 0);

    player_seeking = false;
    PodcastSession_tick();
    CHECK(!PodcastSession_isSeeking());
    CHECK_EQ_INT(player_play_calls, 1);

    player_state = PLAYER_STATE_PAUSED;
    PodcastSession_tick();
    CHECK(PodcastSession_isActive());
}

TEST(start_of_an_episode_that_played_to_its_end_starts_at_zero) {
    reset();
    episodes[0][2].progress_sec = -1;
    CHECK_EQ_INT(PodcastSession_start(kUrl0, "c"), PODCAST_START_PLAYING);
    CHECK_EQ_INT(episodes[0][2].progress_sec, 0);
    CHECK_EQ_INT(value_of(kUrl0, "c"), 0);
}

TEST(start_of_an_episode_that_the_store_does_not_hold_fails) {
    reset();
    CHECK_EQ_INT(PodcastSession_start(kUrl0, "z"), PODCAST_START_FAILED);
    CHECK(!PodcastSession_isActive());
    CHECK(PodcastSession_getFeedUrl() == NULL);
    CHECK_EQ_INT(active_bg, BG_NONE);
}

TEST(start_of_an_episode_that_cannot_play_leaves_the_sound_that_plays) {
    reset();
    PodcastSession_start(kUrl0, "a");
    player_position = 7000;

    CHECK_EQ_INT(PodcastSession_start(kUrl0, "z"), PODCAST_START_FAILED);

    CHECK(PodcastSession_isActive());
    CHECK(strcmp(PodcastSession_getEpisodeGuid(), "a") == 0);
    CHECK_EQ_INT(player_stop_calls, 0);
    CHECK_EQ_INT(active_bg, BG_PODCAST);
}

TEST(start_of_an_episode_with_no_file_leaves_the_sound_that_plays) {
    reset();
    PodcastSession_start(kUrl0, "a");
    missing_file_guid = "b";

    CHECK_EQ_INT(PodcastSession_start(kUrl0, "b"), PODCAST_START_FAILED);

    CHECK(PodcastSession_isActive());
    CHECK(strcmp(PodcastSession_getEpisodeGuid(), "a") == 0);
    CHECK_EQ_INT(player_stop_calls, 0);
    CHECK_EQ_INT(active_bg, BG_PODCAST);
}

TEST(start_stops_the_episode_that_plays_and_saves_its_position) {
    reset();
    PodcastSession_start(kUrl0, "a");
    unsigned serial = PodcastSession_getEpisodeSerial();
    player_position = 12000;

    PodcastSession_start(kUrl1, "p");

    CHECK_EQ_INT(value_of(kUrl0, "a"), 12);
    CHECK(strcmp(PodcastSession_getEpisodeGuid(), "p") == 0);
    CHECK(PodcastSession_getEpisodeSerial() != serial);
    CHECK_EQ_INT(active_bg, BG_PODCAST);
}

int main(void) {
    RUN(progress_save_after_a_refresh_writes_the_episode_of_the_session);
    RUN(end_after_a_refresh_marks_the_episode_of_the_session_only);
    RUN(unsubscribe_of_an_earlier_feed_keeps_the_episode);
    RUN(hint_check_reads_one_episode_where_the_list_did_not_change);
    RUN(lookup_of_a_removed_episode_searches_once_in_each_interval);
    RUN(records_of_a_removed_episode_go_to_that_episode);
    RUN(stop_with_no_episode_leaves_the_player_and_the_background);
    RUN(session_is_active_while_it_seeks_and_while_it_pauses);
    RUN(start_of_an_episode_that_played_to_its_end_starts_at_zero);
    RUN(start_of_an_episode_that_the_store_does_not_hold_fails);
    RUN(start_of_an_episode_that_cannot_play_leaves_the_sound_that_plays);
    RUN(start_of_an_episode_with_no_file_leaves_the_sound_that_plays);
    RUN(start_stops_the_episode_that_plays_and_saves_its_position);
    return test_summary();
}
