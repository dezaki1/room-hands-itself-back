/******************************************************************************
 * board_emu.c - host emulator of the board's serial interface: the real
 * room_core in real time, console keys on stdin, JSON lines on stdout.
 * Used to test the booking server without the board
 * (python server/booking_server.py --emulate). It is NOT the board: the
 * server labels this link "EMULATOR".
 *****************************************************************************/
#include "room_core.h"

#include <stdio.h>
#include <string.h>
#include <stdint.h>

#ifdef _WIN32
#include <windows.h>
static uint32_t ms_now(void) { return (uint32_t)GetTickCount(); }
static void sleep_ms(unsigned ms) { Sleep(ms); }
static int read_key(void)
{
    HANDLE h = GetStdHandle(STD_INPUT_HANDLE);
    DWORD avail = 0;
    if (!PeekNamedPipe(h, NULL, 0, NULL, &avail, NULL) || avail == 0) return -1;
    char c; DWORD n = 0;
    if (!ReadFile(h, &c, 1, &n, NULL) || n == 0) return -1;
    return (unsigned char)c;
}
#else
#include <sys/select.h>
#include <sys/time.h>
#include <unistd.h>
static uint32_t ms_now(void) { struct timeval tv; gettimeofday(&tv, NULL); return (uint32_t)(tv.tv_sec * 1000u + tv.tv_usec / 1000u); }
static void sleep_ms(unsigned ms) { usleep(ms * 1000u); }
static int read_key(void)
{
    fd_set s; struct timeval tv = {0, 0};
    FD_ZERO(&s); FD_SET(0, &s);
    if (select(1, &s, NULL, NULL, &tv) <= 0) return -1;
    char c; return read(0, &c, 1) == 1 ? (unsigned char)c : -1;
}
#endif

static room_t room;
static uint8_t level = 15;
static int persons = -1;
static unsigned change_pm = 0;

static void flush_events(void)
{
    const char *e;
    while ((e = room_take_event(&room)) != NULL) { printf("%s\n", e); }
    fflush(stdout);
}

int main(void)
{
    room_cfg_t cfg;
    room_cfg_default(&cfg);
    uint32_t t0 = ms_now();
    room_init(&room, &cfg, 0);
    room_seed(&room, (uint32_t)ms_now());
    printf("board emulator: room_core on the host (NOT the PSOC board)\n");
    flush_events();
    uint32_t last_hb = 0;
    for (;;)
    {
        uint32_t t = ms_now() - t0;
        int k;
        static char line[32];
        static int  line_len = -1;               /* -1 = not in a '/' command */
        while ((k = read_key()) >= 0)
        {
            if (line_len >= 0)                     /* "/code 1234" + Enter */
            {
                if (k == '\n' || k == '\r')
                {
                    int code;
                    line[line_len] = '\0';
                    if (sscanf(line, "/code %d", &code) == 1) { room_submit_code(&room, t, code); }
                    line_len = -1;
                }
                else if (line_len < (int)sizeof line - 1) { line[line_len++] = (char)k; }
                continue;
            }
            switch (k)
            {
                case '/': line_len = 0; line[line_len++] = '/'; break;
                /* emulator-only: the booker types the code currently on the door */
                case 'c': room_submit_code(&room, t, room_checkin_code(&room)); break;
                case '1': room_input(&room, t, IN_BTN1); break;
                case '2': room_input(&room, t, IN_BTN2); break;
                case 'm': room_input(&room, t, IN_MOTION); break;
                case 'd': room_input(&room, t, IN_DOOR); break;
                case 'h': room_input(&room, t, IN_HOLD); break;
                case 'b': room_input(&room, t, IN_BOOKER); break;
                case 'v': level = 70; break;
                case 'q': level = 15; break;
                case 'p': persons = (persons > 0) ? 0 : 1; break;
                case 'o': if (persons < 0) persons = 0; change_pm = change_pm ? 0u : 80u; break;
                case 'r': t0 = ms_now(); t = 0; last_hb = 0; room_init(&room, &cfg, 0); break;
                default: break;
            }
        }
        room_sound(&room, t, level);
        if (persons >= 0) room_vision(&room, t, (uint8_t)persons, (uint16_t)change_pm);
        room_tick(&room, t);
        flush_events();
        if (t - last_hb >= 2000u)
        {
            last_hb = t;
            room_view_t v; room_view(&room, &v);
            printf("{\"ev\":\"state\",\"room\":\"%s\",\"t\":\"%s\",\"state\":\"%s\",\"empty\":%u}\n",
                   v.room, v.clock, room_state_name(room.state), (unsigned)room.empty_pct);
            fflush(stdout);
        }
        sleep_ms(100);
    }
}
