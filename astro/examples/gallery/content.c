/* Sample content for the gallery. Everything here is invented. */
#include "gallery.h"

const Game GAMES[] = {
    { "Lantern Keep",     "Adventure", "14 h played", "Yesterday",   as_icon_moon,    0x6B4A8F },
    { "Paper Comets",     "Shooter",   "3 h played",  "2 days ago",  as_icon_star,    0x30518A },
    { "Tidewater",        "Puzzle",    "9 h played",  "4 days ago",  as_icon_refresh, 0x2F6B70 },
    { "Hollow Orchard",   "RPG",       "41 h played", "Last week",   as_icon_heart,   0x546D3B },
    { "Kite Season",      "Racing",    "6 h played",  "2 weeks ago", as_icon_wifi,    0x8C4D3D },
    { "Glass Harbor",     "Strategy",  "22 h played", "3 weeks ago", as_icon_grid,    0x3D6E5A },
    { "Moss and Iron",    "Platformer","2 h played",  "Last month",  as_icon_gear,    0x8D6B2F },
    { "Velvet Signal",    "Rhythm",    "11 h played", "Last month",  as_icon_music,   0x8B3F63 },
};
const int GAME_COUNT = (int)AS_LEN(GAMES);

const Album ALBUMS[] = {
    { "Low Tide Hours",  "Marisol Vey",     "2024", 0x2F5F86, 11 },
    { "Soft Machines",   "The Quiet Hours", "2023", 0x7A4A86, 9 },
    { "Night Bus Home",  "Ada Lune",        "2025", 0x8C4D3D, 12 },
    { "Paper Lanterns",  "Koji Ama",        "2022", 0x8D6B2F, 8 },
    { "Field Notes",     "Hollis",          "2021", 0x546D3B, 10 },
    { "Warm Static",     "Junebug",         "2024", 0x8B3F63, 7 },
    { "Slow Orbit",      "Pale Atlas",      "2020", 0x46526D, 13 },
    { "Seafoam",         "Mira Okafor",     "2023", 0x2F6B70, 9 },
    { "Ember Season",    "Lowlight",        "2025", 0x9A5A2E, 10 },
    { "Quiet Arcade",    "Tomo & Wren",     "2022", 0x5D3B78, 12 },
};
const int ALBUM_COUNT = (int)AS_LEN(ALBUMS);

const Track TRACKS[] = {
    { "Harbour Lights", 214 }, { "Tidal Clock", 247 }, { "Salt in the Radio", 198 },
    { "Low Tide Hours", 263 }, { "The Long Pier", 231 }, { "Undertow", 289 },
    { "Gulls at Four", 176 }, { "Shoreline Static", 242 },
};
const int TRACK_COUNT = (int)AS_LEN(TRACKS);

AsArt game_art(int i) {
    const Game *g = &GAMES[i % GAME_COUNT];
    AsArt a = { NULL, g->title, g->last, as_hex(g->tint), g->mark };
    return a;
}
AsArt album_art(int i) {
    const Album *al = &ALBUMS[i % ALBUM_COUNT];
    AsArt a = { NULL, al->title, al->artist, as_hex(al->tint), as_icon_music };
    return a;
}
