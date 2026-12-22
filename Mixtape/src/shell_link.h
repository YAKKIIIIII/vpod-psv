/* Talking to mixtapeshell, Mixtape's player inside SceShell (shell/main.c). Mixtape writes the play order
 * (list.txt), the songs' names (titles.txt) and what it wants (want.txt) in ux0:data/Mixtape/shell/; the plugin reports what it's
 * doing through a message pipe in memory (shell/mixtapeshell_ipc.h). It never writes to the card. */
#pragma once
#include <stdbool.h>
#include <stdint.h>

typedef struct ShellStatus {
    bool valid;
    uint32_t list_id;
    int index, state;        /* state: 0 stopped, 1 playing, 2 paused */
    int pos_ms, len_ms;      /* len 0 = the plugin doesn't know (MP3) */
    uint32_t seq;            /* the last command it acted on */
    unsigned beat;
    char path[512];
    double at;               /* as_time() when pos_ms was true */
    uint64_t sys_at;         /* the same on the system clock (0: not known) */
} ShellStatus;

void shell_poll(void);                 /* reads the status (at most every 250 ms) */
bool shell_alive(void);                /* the plugin's heartbeat moved in the last few seconds */
const ShellStatus *shell_status(void);
double shell_pos_now(void);            /* where the plugin is now, by the system clock; -1: unknown */
/* Sends the play order; returns its id. */
uint32_t shell_send_list(char *const *paths, int n);
/* The songs' names for the quick menu (titles.txt), in the same order as the list. */
void shell_send_titles(uint32_t list_id, char *const *titles, char *const *artists, int n);
/* Sends a command; returns its seq. start_ms -1: keep the song going if it's the same one. */
uint32_t shell_send_want(uint32_t list_id, int index, int start_ms, bool play, int repeat);
/* The order the plugin is playing (list.txt), for picking up where it is; free each path and
 * the array. NULL if there's none. */
char **shell_read_list(int *n, uint32_t *id);
