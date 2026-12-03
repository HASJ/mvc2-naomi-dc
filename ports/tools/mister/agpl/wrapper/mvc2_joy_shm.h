// Pads shared from MiSTer_MVC2 to the game. joy_mask bits are MvC2's buttons
// (the MVC2 core's J1 line; on Pinedra's core the wrapper maps its buttons to
// them): 0 right, 1 left, 2 down, 3 up, 4 LP, 5 HP, 6 A1, 7 LK, 8 HK, 9 A2,
// 10 Start, 11 Coin, 12 Test, 13 Service. The game's first start unpacking its
// data is shown on the OSD from unpack_*: a game sees them when the page is
// that long. The game's netplay puts its state there too (net_*, a line in
// note), for the wrapper's Netplay page.
#ifndef MVC2_JOY_SHM_H
#define MVC2_JOY_SHM_H

#include <stdint.h>

#define MVC2_JOY_SHM_PATH    "/dev/shm/mvc2-joy"
#define MVC2_JOY_SHM_MAGIC   0x3243564Du   /* "MVC2" */
#define MVC2_JOY_SHM_VERSION 1
#define MVC2_JOY_PLAYERS     2

typedef struct {
	uint32_t magic;
	uint32_t version;
	uint32_t joy_mask[MVC2_JOY_PLAYERS];
	int8_t   left_stick_x[MVC2_JOY_PLAYERS];
	int8_t   left_stick_y[MVC2_JOY_PLAYERS];
	int8_t   right_stick_x[MVC2_JOY_PLAYERS];
	int8_t   right_stick_y[MVC2_JOY_PLAYERS];
	uint32_t unpack_kb, unpack_kb_total;   // none while the total is 0
	char     unpack_name[32];
	uint32_t note_serial;
	char     note[96];
	uint32_t net_state;              // MVC2_NET_*, and 0x100 delay-based, 0x200 another version seen, the delay << 16
	uint32_t net_ping;               // ms, ~0 unknown
	char     net_code[24];           // this side's room code, or ""
} MisterJoyShm;

enum { MVC2_NET_OFF, MVC2_NET_CONNECTING, MVC2_NET_PLAYING, MVC2_NET_OVER };
#define MVC2_NET_OTHER 0x200         // connecting: another version seen on this network (never which)
#define MVC2_NET_EXIT 20             // a netplay run's exit: the game started again as it was

#endif
