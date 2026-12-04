/*
 * dc_shinobi.c  Shinobi, the Dreamcast's system library, as far as the game uses it
 *
 * The hardware and the heap need nothing. The console's settings say stereo, its clock is the host's,
 * and the video cable is VGA, the port's screen. The controllers in ports A and B are the host's two
 * players; C and D have nothing, so there is no keyboard. There is no memory card yet: every port
 * answers that it has none, which the game's boot accepts. The modem is not there either.
 */

#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "naomi_host.h"
#include "naomi_input.h"
#include "naomi_state.h"
#include "shinobi.h"

/* ---- start-up, the heap, the boot ROM ---- */

void syHwInit(void) {
    HOST_CRUMB("syHwInit");
}

void syHwInit2(void) {
}

void syHwFinish(void) {
}

void syMallocInit(void* heap, Uint32 size) {
    (void)heap;
    (void)size;
}

void syMallocFinish(void) {
}

void syStartGlobalConstructor(void) {
}

void syStartGlobalDestructor(void) {
}

/* back to the console's menu: the port ends */
void syBtExit(void) {
    host_log("the game went back to the console's menu");
    exit(0);
}

/* a Shift-JIS character's JIS code */
Sint16 syBtFntSjis2Jis(Sint16 sjis) {
    int hi = sjis >> 8 & 0xff, lo = sjis & 0xff;
    hi = (hi - (hi <= 0x9f ? 0x71 : 0xb1)) * 2 + 1;
    if (lo > 0x7f) {
        lo--;
    }
    if (lo >= 0x9e) {
        lo -= 0x7d;
        hi++;
    } else {
        lo -= 0x1f;
    }
    return (Sint16)(hi << 8 | lo);
}

Sint32 syCblCheck(void) {
    return SYE_CBL_VGA;
}

/* ---- the console's settings and clock ---- */

Sint32 syCfgInit(void* work) {
    (void)work;
    return 1;
}

Sint32 syCfgExit(void) {
    return 1;
}

static Sint32 sound_mode = SYD_CFG_STEREO;

Sint32 syCfgGetSoundMode(Sint32* mode) {
    *mode = sound_mode;
    return 1;
}

Sint32 syCfgSetSoundMode(Sint32 mode) {
    sound_mode = mode;
    return 1;
}

/* the console's own number: a host has none, so it is 0 */
Sint32 syCfgGetIndividualID(Sint8* id) {
    memset(id, 0, SYD_CFG_IID_SIZE);
    return 1;
}

Sint32 syRtcInit(void) {
    return 1;
}

Sint32 syRtcGetDate(SYS_RTC_DATE* date) {
    struct tm now, *tm = &now;
    host_clock(&now);
    memset(date, 0, sizeof *date);
    date->year = (Uint16)(tm->tm_year + 1900);
    date->month = (Uint8)(tm->tm_mon + 1);
    date->day = (Uint8)tm->tm_mday;
    date->hour = (Uint8)tm->tm_hour;
    date->minute = (Uint8)tm->tm_min;
    date->second = (Uint8)tm->tm_sec;
    date->dayofweek = (Uint8)tm->tm_wday;
    return 1;
}

/* ---- the controllers ---- */

/* the game keeps these objects' addresses, so they sit in a fixed slot (host_handles.c) */
static struct pd_objects {
    PDS_PERIPHERALINFO pad_info, none_info;
    PDS_PERIPHERAL pads[4];
    PDS_PERIPHERAL none;        /* a socket with nothing in it */
} pd_fallback, *pd;

static struct pd_objects* pd_get(void) {
    if (pd == NULL) {
        pd = host_handle_slot(HOST_SLOT_PD_DC, sizeof *pd, &pd_fallback);
        pd->pad_info.type = PDD_DEVTYPE_CONTROLLER;
        pd->none.off = 0xFFFFFFFF;
        pd->none.info = &pd->none_info;
    }
    return pd;
}

static void pd_link_info(struct pd_objects* o) {
    int i;
    for (i = 0; i < 4; i++) {
        o->pads[i].info = i < 2 ? &o->pad_info : &o->none_info;
    }
}

/* a player's JVS switches as a pad's buttons: B1 to B6 are X, Y, L, A, B and R, the game's
   punches, kicks and assists in the arcade's order */
static const struct {
    uint32_t jvs, pad;
} button_map[] = {
    { JVS_UP, PDD_DGT_KU }, { JVS_DOWN, PDD_DGT_KD }, { JVS_LEFT, PDD_DGT_KL }, { JVS_RIGHT, PDD_DGT_KR },
    { JVS_START, PDD_DGT_ST }, { JVS_B1, PDD_DGT_TX }, { JVS_B2, PDD_DGT_TY }, { JVS_B3, PDD_DGT_TL },
    { JVS_B4, PDD_DGT_TA }, { JVS_B5, PDD_DGT_TB }, { JVS_B6, PDD_DGT_TR },
};

void pdInitPeripheral(Sint32 logic, void* recvbuf, void* sendbuf) {
    struct pd_objects* o = pd_get();
    (void)logic;
    (void)recvbuf;
    (void)sendbuf;
    memset(o->pads, 0, sizeof o->pads);
    pd_link_info(o);
}

void pdExitPeripheral(void) {
}

/* once a frame: the host's controls into the two pads */
void pdExecPeripheralServer(void) {
    const HOST_INPUT* in = host_input();
    int i;
    size_t b;
    for (i = 0; i < 2; i++) {
        PDS_PERIPHERAL* p = &pd_get()->pads[i];
        Uint32 on = 0;
        for (b = 0; b < sizeof button_map / sizeof button_map[0]; b++) {
            if (in->player[i] & button_map[b].jvs) {
                on |= button_map[b].pad;
            }
        }
        p->press = on & ~p->old;
        p->release = ~on & p->old;
        p->on = on;
        p->off = ~on;
        p->old = on;
        p->l = on & PDD_DGT_TL ? 255 : 0;
        p->r = on & PDD_DGT_TR ? 255 : 0;
        p->support = 0;
        p->id = 0;
    }
}

/* a port's first socket (A0, B0, C0, D0) is its controller; the sockets after it hold nothing */
PDS_PERIPHERAL* pdGetPeripheral(Uint32 port) {
    struct pd_objects* o = pd_get();
    PDS_PERIPHERAL* p = port % 6 == 0 && port < 24 ? &o->pads[port / 6] : &o->none;
    host_handle_note(p);
    host_handle_note(p->info);
    return p;
}

PDS_PERIPHERALINFO* pdGetPeripheralInfo(Uint32 port) {
    return pdGetPeripheral(port)->info;
}

Sint32 pdVibMxIsReady(Uint32 port) {
    (void)port;
    return 0;
}

Sint32 pdVibMxStart(Uint32 port, PDS_VIBPARAM* param) {
    (void)port;
    (void)param;
    return 0;
}

Sint32 pdVibMxStop(Uint32 port) {
    (void)port;
    return 0;
}

/* the memory card's screen */
Sint32 pdVmsLcdIsReady(Uint32 port) {
    (void)port;
    return 0;
}

Sint32 pdVmsLcdWrite(Uint32 port, void* image, Sint32 flag) {
    (void)port;
    (void)image;
    (void)flag;
    return 0;
}

Sint32 pdLcdGetDirection(Uint32 port) {
    (void)port;
    return 0;
}

/* the keyboard: none is plugged in */
void pdKbdInit(void) {
}

void pdKbdExit(void) {
}

const PDS_KEYBOARD* pdKbdGetData(Uint32 port) {
    (void)port;
    return NULL;
}

/* ---- the memory card: dc_vmu.c ---- */

/* ---- the modem and the console's network settings: none ---- */

void mdmClose(MDM handle) {
    (void)handle;
}

void mdmFinish(void) {
}

Sint32 ntInfIsNetworkInfo(void) {
    return NTD_ERR_NOINFO;
}

typedef struct {
    Sint32 sound_mode;
    PDS_PERIPHERAL pads[4];
} DC_SHINOBI_STATE;

size_t dc_shinobi_state_size(void) {
    return sizeof(DC_SHINOBI_STATE);
}

void dc_shinobi_state_save(void* out) {
    DC_SHINOBI_STATE s;
    int i;
    memset(&s, 0, sizeof s);
    s.sound_mode = sound_mode;
    memcpy(s.pads, pd_get()->pads, sizeof s.pads);
    for (i = 0; i < 4; i++) {
        s.pads[i].info = NULL;
    }
    memcpy(out, &s, sizeof s);
}

void dc_shinobi_state_load(const void* in) {
    DC_SHINOBI_STATE s;
    struct pd_objects* o = pd_get();
    memcpy(&s, in, sizeof s);
    sound_mode = s.sound_mode;
    memcpy(o->pads, s.pads, sizeof o->pads);
    pd_link_info(o);
}

uint64_t dc_shinobi_state_hash(void) {
    DC_SHINOBI_STATE s;
    const uint8_t* p = (const uint8_t*)&s;
    uint64_t h = 14695981039346656037ULL;
    size_t i;
    dc_shinobi_state_save(&s);
    for (i = 0; i < sizeof s; i++) {
        h ^= p[i];
        h *= 1099511628211ULL;
    }
    return h;
}

/* Shinobi's part of the game's state: the pads, whose presses are told from the frame before */
void dc_pads_state(STATE_ADD add) {
    struct pd_objects* o = pd_get();     /* the pads sit in a fixed slot (host_handles.c) */
    add(o->pads, sizeof o->pads, "pads");
}
