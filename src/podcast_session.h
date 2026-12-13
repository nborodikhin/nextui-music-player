#ifndef __PODCAST_SESSION_H__
#define __PODCAST_SESSION_H__

#ifdef __cplusplus
extern "C" {
#endif

#include <stdbool.h>

// The podcast playback session: the episode that plays, the seek to its saved position, the
// progress save and the step at the end of an episode. It has no screen. Each screen reads its
// state and commands it.

typedef enum {
    PODCAST_START_FAILED,
    PODCAST_START_PLAYING,
    PODCAST_START_SEEKING,
} PodcastStartResult;

// Plays the downloaded episode `guid` of the feed `feed_url` from its saved position. Stops the
// background playback first. An episode that played to its end starts at 0.
// Returns: PODCAST_START_SEEKING while the player seeks to the saved position, and
// PODCAST_START_FAILED when the episode has no file or the file does not load
PodcastStartResult PodcastSession_start(const char* feed_url, const char* guid);

// Starts the playback when the seek is done, saves the position at an interval, and gives the
// played mark to the episode when it ends. Draws nothing and reads no input.
void PodcastSession_tick(void);

// Saves the position and stops the playback. Does nothing when no episode plays.
void PodcastSession_stop(void);

// Writes the position of the episode to its progress record
void PodcastSession_savePosition(void);

// Returns: true from a start that succeeded until a stop or the end of the episode, also while
// the episode seeks or pauses
bool PodcastSession_isActive(void);

// Returns: true while the episode seeks to its saved position after a start
bool PodcastSession_isSeeking(void);

// Returns a number that changes each time an episode starts
unsigned PodcastSession_getEpisodeSerial(void);

// Returns the feed URL of the episode, or NULL when no episode plays. The session keeps the
// string.
const char* PodcastSession_getFeedUrl(void);

// Returns the guid of the episode, or NULL when no episode plays. The session keeps the string.
const char* PodcastSession_getEpisodeGuid(void);

// Returns the duration in milliseconds from the episode metadata, else the duration of the
// decoder
int PodcastSession_getDuration(void);

// Finds the episode that plays in the store as the store is now, and writes its feed index to
// `feed_index` and its episode index to `episode_index`. The indexes are valid until the next
// refresh of the feed or the next unsubscribe.
// Returns: false when no episode plays, or when the store no longer holds the episode
bool PodcastSession_findEpisode(int* feed_index, int* episode_index);

#ifdef __cplusplus
}
#endif

#endif
