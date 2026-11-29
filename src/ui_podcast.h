#ifndef __UI_PODCAST_H__
#define __UI_PODCAST_H__

#ifdef __cplusplus
extern "C" {
#endif

#include <SDL2/SDL.h>
#include <stdbool.h>
#include <stdint.h>

// Artwork and formatting helpers for Podcasts.

// Clear thumbnail and header artwork caches (call from Podcast_cleanup)
void Podcast_clearThumbnailCache(void);

// Lazy load one pending subscription thumbnail from disk.
// Returns true if a thumbnail was loaded.
bool Podcast_loadPendingThumbnails(void);

// Returns a cached circular thumbnail for `key` (`feed_id` or `itunes_id`), or NULL.
SDL_Surface* Podcast_getCachedThumbnail(const char* key);

// Returns true when a non-empty artwork file exists on disk for `feed_id`.
bool Podcast_hasThumbnailFile(const char* feed_id);

// Fetches one uncached artwork from `artwork_url` for `itunes_id`, saves it to disk, and caches
// it in memory. Returns true if an image was fetched.
bool Podcast_fetchArtworkOne(const char* itunes_id, const char* artwork_url, int size);

// Returns the rounded square header artwork for `feed_id` scaled to `size`, or NULL.
SDL_Surface* Podcast_getEpisodeHeaderArt(const char* feed_id, int size);

// The size limit of an artwork image, as fetched from the network
#define PODCAST_ARTWORK_MAX_SIZE (1024 * 1024)

// True where the image data is complete: a JPEG ends with its end marker and a
// PNG with its IEND chunk. A partial download fails to decode.
bool Podcast_imageIsComplete(const uint8_t* data, int size);

// Returns `src` in the ARGB8888 format, for a scale with no loss of the alpha
// channel. Frees `src`. Returns NULL where `src` is NULL.
SDL_Surface* Podcast_surfaceToArgb8888(SDL_Surface* src);

// Formats `seconds` as "MM:SS", or as "H:MM:SS" from one hour. A duration of
// zero or less gives "--:--".
void Podcast_formatDuration(char* buf, int seconds);

#ifdef __cplusplus
}
#endif

#endif
