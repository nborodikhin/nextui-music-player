#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <sys/stat.h>

#include <SDL2/SDL.h>
#include <SDL2/SDL_image.h>

#include "defines.h"
#include "api.h"
#include "podcast.h"
#include "ui_podcast.h"
#include "wget_fetch.h"

SDL_Surface* Podcast_surfaceToArgb8888(SDL_Surface* src) {
    if (!src) return NULL;

    SDL_Surface* converted = SDL_ConvertSurfaceFormat(src, SDL_PIXELFORMAT_ARGB8888, 0);
    SDL_FreeSurface(src);
    return converted;
}

// JPEG: ends with FF D9, PNG: ends with IEND chunk
bool Podcast_imageIsComplete(const uint8_t* data, int size) {
    if (size < 4) return false;
    if (data[0] == 0xFF && data[1] == 0xD8) {
        return (data[size - 2] == 0xFF && data[size - 1] == 0xD9);
    }
    if (data[0] == 0x89 && data[1] == 0x50 && data[2] == 0x4E && data[3] == 0x47) {
        return (size >= 8 &&
                data[size - 4] == 0xAE && data[size - 3] == 0x42 &&
                data[size - 2] == 0x60 && data[size - 1] == 0x82);
    }
    return true;
}

#define THUMBNAIL_CACHE_SIZE 64
typedef struct {
    char feed_id[32];
    SDL_Surface* thumbnail;
} ThumbnailCacheEntry;
static ThumbnailCacheEntry thumbnail_cache[THUMBNAIL_CACHE_SIZE];
static int thumbnail_cache_count = 0;

static SDL_Surface* load_circular_thumbnail_from_surface(SDL_Surface* raw, int size) {
    if (!raw) return NULL;

    SDL_Surface* converted = SDL_ConvertSurfaceFormat(raw, SDL_PIXELFORMAT_ARGB8888, 0);
    if (!converted) return NULL;

    SDL_Surface* scaled = SDL_CreateRGBSurfaceWithFormat(0, size, size, 32, SDL_PIXELFORMAT_ARGB8888);
    if (!scaled) { SDL_FreeSurface(converted); return NULL; }
    SDL_Rect src = {0, 0, converted->w, converted->h};
    SDL_Rect dst = {0, 0, size, size};
    SDL_BlitScaled(converted, &src, scaled, &dst);
    SDL_FreeSurface(converted);

    int radius = size / 2;
    uint32_t* pixels = (uint32_t*)scaled->pixels;
    int pitch = scaled->pitch / 4;
    for (int y = 0; y < size; y++) {
        for (int x = 0; x < size; x++) {
            int dx = x - radius;
            int dy = y - radius;
            if (dx * dx + dy * dy > radius * radius) {
                pixels[y * pitch + x] = 0;
            }
        }
    }

    return scaled;
}

static SDL_Surface* load_circular_thumbnail(const char* path, int size) {
    FILE* f = fopen(path, "rb");
    if (!f) return NULL;

    fseek(f, 0, SEEK_END);
    long fsize = ftell(f);
    fseek(f, 0, SEEK_SET);
    if (fsize <= 0 || fsize > PODCAST_ARTWORK_MAX_SIZE) { fclose(f); return NULL; }

    uint8_t* data = (uint8_t*)malloc(fsize);
    if (!data) { fclose(f); return NULL; }
    if ((long)fread(data, 1, fsize, f) != fsize) { free(data); fclose(f); return NULL; }
    fclose(f);

    if (!Podcast_imageIsComplete(data, fsize)) {
        free(data);
        remove(path);
        return NULL;
    }

    SDL_RWops* rw = SDL_RWFromConstMem(data, fsize);
    SDL_Surface* raw = NULL;
    if (rw) raw = IMG_Load_RW(rw, 1);
    free(data);
    if (!raw) { remove(path); return NULL; }

    SDL_Surface* result = load_circular_thumbnail_from_surface(raw, size);
    SDL_FreeSurface(raw);
    return result;
}

static void cache_thumbnail(const char* cache_key, SDL_Surface* surface) {
    if (thumbnail_cache_count >= THUMBNAIL_CACHE_SIZE) {
        SDL_FreeSurface(thumbnail_cache[0].thumbnail);
        for (int i = 0; i < THUMBNAIL_CACHE_SIZE - 1; i++) {
            thumbnail_cache[i] = thumbnail_cache[i + 1];
        }
        thumbnail_cache_count = THUMBNAIL_CACHE_SIZE - 1;
    }
    ThumbnailCacheEntry* entry = &thumbnail_cache[thumbnail_cache_count];
    strncpy(entry->feed_id, cache_key, sizeof(entry->feed_id) - 1);
    entry->feed_id[sizeof(entry->feed_id) - 1] = '\0';
    entry->thumbnail = surface;
    thumbnail_cache_count++;
}

static SDL_Surface* find_cached_thumbnail(const char* cache_key) {
    if (!cache_key || !cache_key[0]) return NULL;
    for (int i = 0; i < thumbnail_cache_count; i++) {
        if (strcmp(thumbnail_cache[i].feed_id, cache_key) == 0 && thumbnail_cache[i].thumbnail) {
            return thumbnail_cache[i].thumbnail;
        }
    }
    return NULL;
}

SDL_Surface* Podcast_getCachedThumbnail(const char* key) {
    return find_cached_thumbnail(key);
}

bool Podcast_hasThumbnailFile(const char* feed_id) {
    if (!feed_id || !feed_id[0]) return false;
    char feed_dir[512];
    Podcast_getFeedDataPath(feed_id, feed_dir, sizeof(feed_dir));
    char art_path[768];
    snprintf(art_path, sizeof(art_path), "%s/artwork.jpg", feed_dir);
    struct stat st;
    return stat(art_path, &st) == 0 && st.st_size > 0;
}

static bool subscription_thumb_load_one(const char* feed_id, int size) {
    if (!feed_id || !feed_id[0] || size <= 0) return false;
    if (find_cached_thumbnail(feed_id)) return false;

    char feed_dir[512];
    Podcast_getFeedDataPath(feed_id, feed_dir, sizeof(feed_dir));
    char art_path[768];
    snprintf(art_path, sizeof(art_path), "%s/artwork.jpg", feed_dir);

    SDL_Surface* thumb = load_circular_thumbnail(art_path, size);
    if (thumb) {
        cache_thumbnail(feed_id, thumb);
        return true;
    }
    return false;
}

#define PODCAST_CACHE_PARENT SDCARD_PATH "/.cache"
#define PODCAST_CACHE_DIR    SDCARD_PATH "/.cache/podcast"

static void get_artwork_cache_path(const char* itunes_id, char* path, int path_size) {
    snprintf(path, path_size, PODCAST_CACHE_DIR "/%s.jpg", itunes_id);
}

bool Podcast_fetchArtworkOne(const char* itunes_id, const char* artwork_url, int size) {
    if (!itunes_id || !itunes_id[0] || !artwork_url || !artwork_url[0] || size <= 0) return false;
    if (find_cached_thumbnail(itunes_id)) return false;

    char cache_path[768];
    get_artwork_cache_path(itunes_id, cache_path, sizeof(cache_path));
    SDL_Surface* thumb = load_circular_thumbnail(cache_path, size);
    if (thumb) {
        cache_thumbnail(itunes_id, thumb);
        return true;
    }

    static uint8_t art_buf[PODCAST_ARTWORK_MAX_SIZE];
    int dl_size = wget_fetch_bytes(artwork_url, art_buf, PODCAST_ARTWORK_MAX_SIZE);
    if (dl_size <= 0 || !Podcast_imageIsComplete(art_buf, dl_size)) return false;

    mkdir(PODCAST_CACHE_PARENT, 0755);
    mkdir(PODCAST_CACHE_DIR, 0755);
    FILE* f = fopen(cache_path, "wb");
    if (f) {
        fwrite(art_buf, 1, dl_size, f);
        fclose(f);
    }

    SDL_RWops* rw = SDL_RWFromConstMem(art_buf, dl_size);
    if (!rw) return false;
    SDL_Surface* raw = IMG_Load_RW(rw, 1);
    if (!raw) return false;

    thumb = load_circular_thumbnail_from_surface(raw, size);
    SDL_FreeSurface(raw);
    if (!thumb) return false;

    cache_thumbnail(itunes_id, thumb);
    return true;
}

static SDL_Surface* episode_header_art = NULL;
static char episode_header_feed_id[17] = {0};
static int episode_header_art_size = 0;

void Podcast_clearThumbnailCache(void) {
    for (int i = 0; i < thumbnail_cache_count; i++) {
        if (thumbnail_cache[i].thumbnail) {
            SDL_FreeSurface(thumbnail_cache[i].thumbnail);
            thumbnail_cache[i].thumbnail = NULL;
        }
        thumbnail_cache[i].feed_id[0] = '\0';
    }
    thumbnail_cache_count = 0;
    if (episode_header_art) {
        SDL_FreeSurface(episode_header_art);
        episode_header_art = NULL;
    }
    episode_header_feed_id[0] = '\0';
    episode_header_art_size = 0;
}

bool Podcast_loadPendingThumbnails(void) {
    int sub_count = Podcast_getSubscriptionCount();
    if (sub_count == 0) return false;

    PodcastFeed* feeds = Podcast_getSubscriptions(NULL);
    int thumb_size = SCALE1(PILL_SIZE) * 3 / 2 - SCALE1(4) * 2;

    for (int i = 0; i < sub_count; i++) {
        if (subscription_thumb_load_one(feeds[i].feed_id, thumb_size)) return true;
    }
    return false;
}

static SDL_Surface* load_rounded_thumbnail(const char* path, int size, int radius) {
    FILE* f = fopen(path, "rb");
    if (!f) return NULL;

    fseek(f, 0, SEEK_END);
    long fsize = ftell(f);
    fseek(f, 0, SEEK_SET);
    if (fsize <= 0 || fsize > PODCAST_ARTWORK_MAX_SIZE) { fclose(f); return NULL; }

    uint8_t* data = (uint8_t*)malloc(fsize);
    if (!data) { fclose(f); return NULL; }
    if ((long)fread(data, 1, fsize, f) != fsize) { free(data); fclose(f); return NULL; }
    fclose(f);

    if (!Podcast_imageIsComplete(data, fsize)) {
        free(data);
        remove(path);
        return NULL;
    }

    SDL_RWops* rw = SDL_RWFromConstMem(data, fsize);
    SDL_Surface* raw = NULL;
    if (rw) raw = IMG_Load_RW(rw, 1);
    free(data);
    if (!raw) { remove(path); return NULL; }

    SDL_Surface* converted = SDL_ConvertSurfaceFormat(raw, SDL_PIXELFORMAT_ARGB8888, 0);
    SDL_FreeSurface(raw);
    if (!converted) return NULL;

    SDL_Surface* scaled = SDL_CreateRGBSurfaceWithFormat(0, size, size, 32, SDL_PIXELFORMAT_ARGB8888);
    if (!scaled) { SDL_FreeSurface(converted); return NULL; }
    SDL_Rect src_r = {0, 0, converted->w, converted->h};
    SDL_Rect dst_r = {0, 0, size, size};
    SDL_BlitScaled(converted, &src_r, scaled, &dst_r);
    SDL_FreeSurface(converted);

    if (radius > 0) {
        uint32_t* pixels = (uint32_t*)scaled->pixels;
        int pitch_px = scaled->pitch / 4;
        for (int py = 0; py < size; py++) {
            for (int px = 0; px < size; px++) {
                int cx = -1, cy = -1;
                if (px < radius && py < radius) { cx = radius; cy = radius; }
                else if (px >= size - radius && py < radius) { cx = size - 1 - radius; cy = radius; }
                else if (px < radius && py >= size - radius) { cx = radius; cy = size - 1 - radius; }
                else if (px >= size - radius && py >= size - radius) { cx = size - 1 - radius; cy = size - 1 - radius; }
                if (cx >= 0 && (px - cx) * (px - cx) + (py - cy) * (py - cy) > radius * radius) {
                    pixels[py * pitch_px + px] = 0;
                }
            }
        }
    }

    return scaled;
}

SDL_Surface* Podcast_getEpisodeHeaderArt(const char* feed_id, int size) {
    if (!feed_id || !feed_id[0] || size <= 0) return NULL;
    if (episode_header_art && strcmp(episode_header_feed_id, feed_id) == 0
        && episode_header_art_size == size) {
        return episode_header_art;
    }

    if (episode_header_art) {
        SDL_FreeSurface(episode_header_art);
        episode_header_art = NULL;
    }
    episode_header_art_size = 0;
    episode_header_feed_id[0] = '\0';

    char feed_dir[512];
    Podcast_getFeedDataPath(feed_id, feed_dir, sizeof(feed_dir));
    char art_path[768];
    snprintf(art_path, sizeof(art_path), "%s/artwork.jpg", feed_dir);

    episode_header_art = load_rounded_thumbnail(art_path, size, SCALE1(8));
    if (episode_header_art) {
        strncpy(episode_header_feed_id, feed_id, sizeof(episode_header_feed_id) - 1);
        episode_header_feed_id[sizeof(episode_header_feed_id) - 1] = '\0';
        episode_header_art_size = size;
    }
    return episode_header_art;
}

void Podcast_formatDuration(char* buf, int seconds) {
    if (seconds <= 0) {
        strcpy(buf, "--:--");
        return;
    }
    int h = seconds / 3600;
    int m = (seconds % 3600) / 60;
    int s = seconds % 60;
    if (h > 0) {
        sprintf(buf, "%d:%02d:%02d", h, m, s);
    } else {
        sprintf(buf, "%02d:%02d", m, s);
    }
}
