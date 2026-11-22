/*
 * versus_rec.c  Recording of local versus matches started from the game's own menu (see versus_rec.h)
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#ifdef _WIN32
#include <direct.h>
#define MKDIR(p) _mkdir(p)
#define RMDIR(p) _rmdir(p)
#else
#include <sys/stat.h>
#include <unistd.h>
#define MKDIR(p) mkdir(p, 0777)
#define RMDIR(p) rmdir(p)
#endif

#include "versus_rec.h"
#include "replay.h"
#include "replay_store.h"
#include "playback.h"
#include "ggpo_glue.h"
#include "training_rec.h"
#include "training_resync.h"
#include "mvc2_match_api.h"
#include "naomi_host.h"
#include "naomi_input.h"
#include "patch_dll.h"
#include "rd.h"
#include "savestate.h"
#include "vs_names.h"

#define HOME_VERSUS_MODE 1u     /* HOME_VERSUS in include/system.h */
#define HOME_TRAINING_MODE 2u   /* HOME_TRAINING */
#define TASK_GAME 2u            /* the game task: its selects and fights */
#define CANON_TIME 946684800LL

static struct {
    int on;                 /* a match is being recorded */
    int disabled;           /* the canonical boot failed once: leave the menu's versus alone */
    int forced;             /* the check runs it in a headless run */
    int seen_fight;
    uint32_t frame;
    uint16_t p1, p2;        /* this frame's input, as the game reads it */
    char path[600];
    char journal[600];      /* its journal while it is recorded, "" if it has none */
    /* the canonical boot's state before the match starts, kept for the session's later matches: one boot per session */
    SAVESTATE* ready;
    int ready_restarts;     /* host_restart_count() when it was taken */
    char ready_patch[32];
    int boots;              /* canonical boots done, for the check */
    int menu_boot;          /* a recorded session has ended: a normal start to the mode menu before the next frame */
    int menu_boots;         /* done, for the check */
} V;

static void drop_ready(void) {
    if (V.ready != NULL) {
        savestate_free(V.ready);
        V.ready = NULL;
    }
}

/* the versus session is over. Left for the menus (QUIT, another mode), the game starts again normally next frame:
   the canonical boot read no memory card, forced the unlocks and fixed the clock, and a normal start gives the card,
   the unlocks and saving back. At a quit or a game switch only the canonical clock and unlocks are turned off */
static void end_session(int to_menu) {
    if (V.ready != NULL) {
        if (to_menu) {
            V.menu_boot = 1;
        } else {
            host_set_netplay_canonical(0);
            host_clock_set_override(0, 0);
        }
    }
    drop_ready();
}

/* training entered from the menu records a session as --training does: a canonical boot into training, then the
   session (training_rec.c); it ends, and the game starts again normally, when the game leaves training */
static int training_allowed(void) {
    if (V.disabled || ggpo_glue_is_active() || pb_active() || trsess_rec_active()) {
        return 0;
    }
    return V.forced || !host_is_headless() || getenv("MVC2_RECORD_LOCAL") != NULL;
}

static void training_frame(const MVC2_MATCH_INFO* mi) {
    if (!mi->has_home_mode || mi->home_mode != HOME_TRAINING_MODE || !mi->in_select || !training_allowed()) {
        return;
    }
    host_log("training: at the select; recording a session");
    if (!trsess_live_begin()) {
        host_log("training: the canonical boot failed; this training is not recorded");
        V.disabled = 1;
    }
}

/* the canonical state before the match's start: a boot the first time in a session, the kept snapshot after */
static int reach_ready(const char* id) {
    if (V.ready != NULL && V.ready_restarts == host_restart_count() && strcmp(V.ready_patch, id) == 0 &&
        savestate_load(V.ready)) {
        return 1;
    }
    drop_ready();
    if (!replay_boot_canonical_ready(id, CANON_TIME)) {
        return 0;
    }
    V.boots++;
    V.ready = savestate_alloc();
    if (V.ready != NULL && !savestate_save(V.ready)) {
        drop_ready();
    }
    V.ready_restarts = host_restart_count();
    snprintf(V.ready_patch, sizeof V.ready_patch, "%s", id);
    return 1;
}

int versus_rec_active(void) {
    return V.on;
}

static int get_info(MVC2_MATCH_INFO* mi) {
    const HOST_PROGRAM* prog = board_program();
    if (prog == NULL || prog->match == NULL) {
        return 0;
    }
    memset(mi, 0, sizeof *mi);      /* an older patch fills less of it */
    prog->match->get_info(mi);
    return mi->ready;
}

static int allowed(void) {
    if (V.disabled || ggpo_glue_is_active() || pb_active() || trsess_rec_active()) {
        return 0;
    }
    return V.forced || !host_is_headless() || getenv("MVC2_RECORD_LOCAL") != NULL;
}

static void start(void) {
    char dir[512], stamp[40], id[32];
    time_t now = time(NULL);
    struct tm when;     /* copied now: the boot's clock reuses localtime's buffer */
    uint32_t seed = (uint32_t)now * 2654435761u;
    struct tm* tm = localtime(&now);
    uint8_t carry[MVC2R_CARRY_MAX];
    uint32_t carry_len;

    snprintf(id, sizeof id, "%s", patch_dll_active_id());
    if (tm != NULL) {
        when = *tm;
    } else {
        memset(&when, 0, sizeof when);
    }
    /* the options and the versus record, from the game as it is, before the canonical start forgets them */
    carry_len = replay_carry_get(carry, sizeof carry);
    if (!reach_ready(id) || !replay_canonical_start(seed, MVC2R_START_CHAR_SELECT)) {
        host_log("versus: the canonical boot failed; local versus matches are not recorded");
        drop_ready();
        V.disabled = 1;
        return;
    }
    replay_carry_apply(carry, carry_len);
    snprintf(dir, sizeof dir, "%s", replay_store_root());    /* written here, then filed in its set's folder */
    MKDIR(dir);
    strftime(stamp, sizeof stamp, "%Y-%m-%d_%H%M%S", &when);
    snprintf(V.path, sizeof V.path, "%s/local_%s.mvc2r", dir, stamp);
    replay_rec_begin(V.path, id, seed, CANON_TIME, MVC2R_START_CHAR_SELECT, 0, "LOCAL-P1", "LOCAL-P2", "P1", "P2",
                     0, 0);
    replay_rec_set_carry(carry, carry_len);
    snprintf(V.journal, sizeof V.journal, "%s/local_%s.journal", dir, stamp);
    if (!replay_rec_journal(V.journal)) {
        V.journal[0] = 0;       /* no journal: the replay is kept as it is, with no resync points */
    }
    V.on = 1;
    V.seen_fight = 0;
    V.frame = 0;
    host_log("versus: recording %s", V.path);
}

static void journal_of(const char* path, char* out, size_t cap);
static int file_exists(const char* path);

/* the match is filed: its journal goes beside it, and a seal process turns the two into a replay with resync points.
   Whatever fails, the journal is deleted, and the replay stays as it was recorded */
static void seal_filed(void) {
    char target[600];

    if (V.journal[0] == 0) {
        return;
    }
    journal_of(V.path, target, sizeof target);
    if (strcmp(target, V.journal) != 0) {
        if (file_exists(target) || rename(V.journal, target) != 0) {
            remove(V.journal);      /* one is there already, or it cannot be moved */
            V.journal[0] = 0;
            return;
        }
        snprintf(V.journal, sizeof V.journal, "%s", target);
    }
    if (!file_exists(V.journal)) {      /* the journal went bad while it was written */
        V.journal[0] = 0;
        return;
    }
    if (!trrs_seal_spawn("--replay-seal", "versus", V.path, V.journal, "seal.log")) {
        host_log("versus: the seal did not start; the journal stays beside %s", V.path);
    }
    V.journal[0] = 0;
}

static void finish(void) {
    if (!V.on) {
        return;
    }
    V.on = 0;
    if (V.seen_fight) {
        char id[2][16], name[2][32];
        int side;
        for (side = 0; side < 2; side++) {     /* entered at this match's select, or before */
            vs_names_for_replay(side, id[side], sizeof id[side], name[side], sizeof name[side]);
        }
        replay_rec_set_players(id[0], id[1], name[0], name[1]);
        if (replay_rec_finish_and_save()) {
            replay_store_file(V.path, V.path, sizeof V.path);
            seal_filed();
        } else if (V.journal[0] != 0) {
            remove(V.journal);      /* the replay was not saved */
        }
    } else {
        replay_rec_discard();       /* left the select without a fight: nothing worth keeping */
        host_log("versus: no fight in %s; not kept", V.path);
    }
    if (V.journal[0] != 0) {
        remove(V.journal);          /* no way out of finish keeps a journal that nothing will seal */
        V.journal[0] = 0;
    }
}

void versus_rec_before_frame(void) {
    MVC2_MATCH_INFO mi;
    const HOST_INPUT* in;

    if (V.menu_boot) {
        V.menu_boot = 0;
        V.menu_boots++;
        replay_boot_normal_menu();
        return;
    }
    if (!V.on) {
        if (!get_info(&mi)) {
            return;
        }
        training_frame(&mi);
        if (!allowed() || !mi.has_home_mode || mi.home_mode != HOME_VERSUS_MODE || !mi.in_select) {
            return;
        }
        host_log("versus: a versus select (mode=%u r0=%u r1=%u vs=%u ready=%u)", mi.home_mode, mi.routine_0, mi.routine_1,
                 mi.vs_st, mi.ready);
        start();
        if (!V.on) {
            return;
        }
    }
    in = host_input();
    V.p1 = net_pack_input(in->player[0]);
    V.p2 = net_pack_input(in->player[1]);
}

void versus_rec_after_frame(void) {
    MVC2_MATCH_INFO mi;

    if (!V.on) {
        /* a training session (from the menu or --training) ends when the game leaves training */
        if (trsess_rec_active() && !pb_active() && get_info(&mi) && mi.has_carry &&
            (mi.task_no != TASK_GAME || mi.home_mode != HOME_TRAINING_MODE)) {
            host_log("training: left training; the session is saved and the game starts again");
            trsess_live_end();
            V.menu_boot = 1;
        } else if (trsess_rec_active() && !pb_active() && trsess_rec_fight_seen() && get_info(&mi) && mi.in_select &&
                   mi.home_mode == HOME_TRAINING_MODE) {
            /* back at the select to change the team: this session is saved, and the select starts the next one (a
               canonical boot there, with the settings carried; training_frame) */
            host_log("training: back at the select; the session is saved and the next fight starts a new one");
            trsess_live_end();
        }
        return;
    }
    replay_rec_push_frame(V.p1, V.p2, 0);
    V.frame++;
    replay_rec_note_live(V.frame);
    if (!get_info(&mi)) {
        finish();
        return;
    }
    if (mi.in_fight) {
        V.seen_fight = 1;
    }
    /* back at the select after a fight (character select or a rematch), or out of versus: this match is over */
    if (V.seen_fight && mi.in_select) {
        finish();
    } else if ((mi.has_home_mode && mi.home_mode != HOME_VERSUS_MODE) || (mi.has_carry && mi.task_no != TASK_GAME)) {
        finish();
        end_session(1);     /* the next versus boots again */
    }
}

void versus_rec_stop(void) {
    finish();
    end_session(0);
}

/* ---- check ---- */

/* P1 walks in and chains light to hard attacks at a P2 that does nothing, so that characters fall */
static uint16_t attack_input(int t) {
    int m = t % 40;
    uint32_t p = 0;
    if (m < 4) p = JVS_B1;
    else if (m >= 8 && m < 12) p = JVS_B4;
    else if (m >= 16 && m < 20) p = JVS_B2;
    else if (m >= 24 && m < 28) p = JVS_B5;
    else p = JVS_RIGHT;
    return net_pack_input(p);
}

static void run_frame(uint16_t p1, uint16_t p2) {
    HOST_INPUT in;
    memset(&in, 0, sizeof in);
    in.player[0] = net_unpack_input(p1);
    in.player[1] = net_unpack_input(p2);
    host_set_input(&in);
    versus_rec_before_frame();      /* the main loop's order (main_sdl.c) */
    trsess_rec_frame();
    naomi_run_frame();
    trsess_rec_frame_done();
    versus_rec_after_frame();
}

/* the prompt after the fight: a moment, then DOWN as many times as the choice and LP (0 rematch, 1 character
   select, 2 quit) */
static uint16_t prompt_input(int t, int choice) {
    if (t < 60) return 0;
    t -= 60;
    if (t / 8 < choice) return t % 8 == 0 ? net_pack_input(JVS_DOWN) : 0;
    t -= choice * 8;
    return t >= 4 && t < 8 ? net_pack_input(JVS_B1) : 0;
}

/* one match from the select (or a rematch's skipped select): the select's scripted picks, the attack, then each
   player's prompt answered with their choice (-1: no answer), until the recorder has closed the file; 0 if it never
   did */
static int play_match(int choice1, int choice2, int vary_p2, char* out_path, size_t cap, int* out_fought) {
    int f, fight_t = -1, prompt_t = -1;
    MVC2_MATCH_INFO mi;
    for (f = 0; f < 12000; f++) {
        uint16_t p1 = 0, p2 = 0;
        int was_on, have = get_info(&mi);
        if (fight_t < 0 && have && mi.in_fight) {
            fight_t = 0;
        }
        if (fight_t >= 0 && prompt_t < 0 && have && mi.match_over && !mi.in_fight) {
            prompt_t = 0;
        }
        if (prompt_t >= 0) {
            p1 = choice1 >= 0 ? prompt_input(prompt_t, choice1) : 0;
            p2 = choice2 >= 0 ? prompt_input(prompt_t + 20, choice2) : 0;     /* a little before P1 */
            prompt_t++;
        } else if (fight_t >= 0) {
            p1 = attack_input(fight_t++);
        } else {
            replay_scripted_match_inputs(f, &p1, &p2);     /* its picks, then the presses that finish the select */
            if (vary_p2) {
                uint32_t v = net_unpack_input(p2);
                if (v & JVS_B1) {
                    v = (v & ~(uint32_t)JVS_B1) | JVS_B2;   /* HP for LP: another colour */
                }
                if (f % 12 == 6 || (f < 45 && f % 2 == 0)) {
                    v |= JVS_RIGHT;     /* the cursor kept moving: other characters, and the handicap at the stage */
                }
                p2 = net_pack_input(v);
            }
        }
        was_on = V.on;
        run_frame(p1, p2);
        if (f == 0 && !V.on) {
            host_log("VERSUS_REC FAIL: the recorder did not start at the versus select");
            return 0;
        }
        if (was_on && V.on && f > 0) {
            snprintf(out_path, cap, "%s", V.path);
        }
        if (was_on && !V.on) {
            snprintf(out_path, cap, "%s", V.path);      /* where it was filed */
            *out_fought = fight_t >= 0;
            host_log("VERSUS_REC: a match ended after %d frames (fight %d frames, prompt %d frames)", f + 1, fight_t,
                     prompt_t);
            return 1;
        }
    }
    host_log("VERSUS_REC FAIL: the match did not end in %d frames", f);
    return 0;
}

static int same_teams(const MVC2R_HEADER* a, const MVC2R_HEADER* b) {
    return memcmp(a->teams, b->teams, sizeof a->teams) == 0 && a->stage_no == b->stage_no;
}

static int load_hdr(const char* path, MVC2R_HEADER* out) {
    MVC2R_FILE file;
    mvc2r_init(&file);
    if (!mvc2r_load(&file, path)) return 0;
    *out = file.hdr;
    mvc2r_free(&file);
    return 1;
}

static int resim(const char* path, uint32_t* out_kos, uint8_t* out_carry, uint32_t* out_carry_len) {
    MVC2R_FILE file;
    uint32_t i, mismatches;
    mvc2r_init(&file);
    if (!mvc2r_load(&file, path)) {
        host_log("VERSUS_REC FAIL: %s does not load", path);
        return 0;
    }
    *out_kos = 0;
    for (i = 0; i < file.chapter_count; i++) {
        *out_kos += file.chapters[i].kind == MVC2R_CH_KO;
    }
    memcpy(out_carry, file.carry, file.carry_len);
    *out_carry_len = file.carry_len;
    mvc2r_free(&file);
    if (!replay_session_open(path)) {
        host_log("VERSUS_REC FAIL: the recording %s does not open", path);
        return 0;
    }
    while (pb_cur() < pb_frame_count() && pb_step(0, 0)) {
    }
    mismatches = pb_mismatches();
    replay_session_close();
    if (mismatches != 0) {
        host_log("VERSUS_REC FAIL: %s does not re-simulate (%u mismatches)", path, mismatches);
        return 0;
    }
    return 1;
}

/* the record bytes of a carried state: side 0's wins, losses and draws, then side 1's (after the version and the
   options; see dc_match_get_carry) */
#define CARRY_REC(c, side, k) ((c)[1 + 64 + (side) * 5 + (k)])
#define REMATCH_HANDICAP(w) (1 + 64 + 10 + 4 + (w) * 6 + 5)
#define CARRY_GAMES(c, side) (CARRY_REC(c, side, 0) + CARRY_REC(c, side, 1) + CARRY_REC(c, side, 2))

/* training from the mode menu records a session through its fight, and leaving it (the game's own reset: START and
   the four attack buttons) saves the session and starts the game normally to the menu again */
static int check_training(void) {
    const HOST_PROGRAM* prog = board_program();
    MVC2_MATCH_INFO mi;
    char dir[256], file[300];
    int f, boots = V.menu_boots;

    prog->match->start_training();     /* as the menu's TRAINING does: the game in training, at its select */
    for (f = 0; f < 3 && !trsess_rec_active(); f++) {
        run_frame(0, 0);
    }
    if (!trsess_rec_active()) {
        host_log("VERSUS_REC FAIL: training entered from the menu does not record");
        return 0;
    }
    snprintf(dir, sizeof dir, "%s", trsess_live_dir());
    /* through the select to the fight (a session that never reaches it is not kept), then a while in it */
    for (f = 0; f < 3000 && !trsess_rec_fight_seen(); f++) {
        run_frame(net_pack_input((f % 30) < 2 ? JVS_B1 : 0u), 0);
    }
    if (!trsess_rec_fight_seen()) {
        host_log("VERSUS_REC FAIL: training from the menu did not reach the fight");
        return 0;
    }
    for (f = 0; f < 300; f++) {
        run_frame(0, 0);
    }
    run_frame(net_pack_input(JVS_START | JVS_B1 | JVS_B2 | JVS_B4 | JVS_B5), 0);  /* held longer, it resets the menu too */
    for (f = 0; f < 10 && V.menu_boots == boots; f++) {
        run_frame(0, 0);
    }
    for (f = 0; f < 5; f++) {
        run_frame(0, 0);
    }
    get_info(&mi);
    if (trsess_rec_active() || V.menu_boots != boots + 1 || mi.task_no != 3) {
        host_log("VERSUS_REC FAIL: leaving training did not save the session and start normally (recording %d, "
                 "menu starts %d, task %u)", trsess_rec_active(), V.menu_boots - boots, mi.task_no);
        return 0;
    }
    snprintf(file, sizeof file, "%s/session.mvc2t", dir);
    if (dir[0] == 0 || remove(file) != 0) {
        host_log("VERSUS_REC FAIL: no training session was saved in %s", dir);
        return 0;
    }
    snprintf(file, sizeof file, "%s/notes.md", dir);
    remove(file);
    RMDIR(dir);
    host_log("VERSUS_REC: training from the menu recorded and saved a session, then the game started normally");
    return 1;
}

/* a versus select reached without the canonical boot (as from the menu), with options and a record already set. The
   recorder boots canonically once and records three matches: the first; then both players answer REMATCH (no
   select, the same teams and stage); then P1 answers CHARACTER SELECT and P2 REMATCH (a select where P2 keeps their
   characters and colours); then P1 answers QUIT, which ends the session and starts the game normally to the mode
   menu. The round time and the record carry into every file, KOs are captured, and each file re-simulates with no
   mismatch. Then training from the menu records a session until the game leaves it */
static void dir_of(const char* path, char* out, size_t cap) {
    char* s;
    snprintf(out, cap, "%s", path);
    s = strrchr(out, '/');
    if (s == NULL || (strrchr(out, '\\') != NULL && strrchr(out, '\\') > s)) {
        s = strrchr(out, '\\');
    }
    if (s != NULL) {
        *s = 0;
    } else {
        out[0] = 0;
    }
}

/* ---- the resync case: each filed match has a journal beside it, which a seal turns into points ---- */

/* the journal of a filed replay: the same name with .journal */
static void journal_of(const char* path, char* out, size_t cap) {
    char* dot;
    snprintf(out, cap, "%.599s", path);     /* a path is at most 600 bytes here */
    dot = strrchr(out, '.');
    if (dot != NULL && strcmp(dot, ".mvc2r") == 0) {
        *dot = 0;
    }
    snprintf(out + strlen(out), cap - strlen(out), ".journal");
}

static int file_exists(const char* path) {
    FILE* f = fopen(path, "rb");
    if (f == NULL) return 0;
    fclose(f);
    return 1;
}

/* the whole file in memory (free it), or NULL */
static uint8_t* read_all(const char* path, size_t* out_len) {
    FILE* f = fopen(path, "rb");
    uint8_t* buf = NULL;
    long len;
    *out_len = 0;
    if (f == NULL) return NULL;
    if (fseek(f, 0, SEEK_END) == 0 && (len = ftell(f)) > 0 && fseek(f, 0, SEEK_SET) == 0) {
        buf = (uint8_t*)malloc((size_t)len);
        if (buf != NULL && fread(buf, 1, (size_t)len, f) != (size_t)len) {
            free(buf);
            buf = NULL;
        }
        if (buf != NULL) *out_len = (size_t)len;
    }
    fclose(f);
    return buf;
}

static int same_bytes(const uint8_t* a, size_t a_len, const uint8_t* b, size_t b_len) {
    return a != NULL && b != NULL && a_len == b_len && memcmp(a, b, a_len) == 0;
}

/* the file's magic is MVC2R and this version byte */
static int has_magic(const char* path, uint8_t version) {
    uint8_t want[6] = { 'M', 'V', 'C', '2', 'R', 0 };
    uint8_t got[6] = { 0 };
    FILE* f = fopen(path, "rb");
    want[5] = version;
    if (f == NULL) return 0;
    if (fread(got, 1, sizeof got, f) != sizeof got) memset(got, 0, sizeof got);
    fclose(f);
    return memcmp(got, want, sizeof want) == 0;
}

static int copy_to(const char* from, const char* to) {
    size_t len = 0;
    uint8_t* b = read_all(from, &len);
    FILE* f = b != NULL ? fopen(to, "wb") : NULL;
    int ok = f != NULL && fwrite(b, 1, len, f) == len;
    if (f != NULL) ok = fclose(f) == 0 && ok;
    free(b);
    return ok;
}

/* MVC2_RESYNC_KEEP=<name>: the changed replay and its journal, before they are sealed, are copied to <name>.mvc2r and
   <name>.journal, so that the seal process (--replay-seal) can be tried on a replay that needs points */
static void keep_resync_pair(const char* path, const char* journal) {
    const char* name = getenv("MVC2_RESYNC_KEEP");
    char to[300];
    if (name == NULL || name[0] == 0) return;
    snprintf(to, sizeof to, "%s.mvc2r", name);
    copy_to(path, to);
    snprintf(to, sizeof to, "%s.journal", name);
    copy_to(journal, to);
    host_log("VERSUS_REC resync: kept the changed replay and its journal as %s.*", name);
}

static int resync_fail(const char* why);

/* the startup cleaning of journals a crash left: with no replay beside them they go, beside one they stay, and one that is
   open (another instance recording) is left. Planted at the root and in the set's folder */
static int check_stale_journals(const char* set_dir) {
    const char* root = replay_store_root();
    char name[8][700];
    FILE* busy;
    int i, ok;

    snprintf(name[0], sizeof name[0], "%s/stale_a.journal", root);              /* goes */
    snprintf(name[1], sizeof name[1], "%s/stale_b.journal", root);              /* stays: its replay is beside it */
    snprintf(name[2], sizeof name[2], "%s/stale_b.mvc2r", root);
    snprintf(name[3], sizeof name[3], "%s/stale_c.journal", set_dir);           /* goes */
    snprintf(name[4], sizeof name[4], "%s/stale_d.journal", set_dir);           /* stays */
    snprintf(name[5], sizeof name[5], "%s/stale_d.mvc2r", set_dir);
    snprintf(name[6], sizeof name[6], "%s/stale_e.journal", set_dir);           /* stays: it is open */
    snprintf(name[7], sizeof name[7], "%s/stale_f.txt", root);                  /* stays: not a journal */
    for (i = 0; i < 8; i++) {
        FILE* f = fopen(name[i], "wb");
        if (f == NULL) {
            return resync_fail("cannot plant the stale journals");
        }
        fputs("x", f);
        fclose(f);
    }
    busy = fopen(name[6], "wb");
    replay_clean_stale_journals();
    if (busy != NULL) {
        fclose(busy);
    }
    ok = !file_exists(name[0]) && file_exists(name[1]) && file_exists(name[2]) && !file_exists(name[3]) &&
         file_exists(name[4]) && file_exists(name[5]) && (busy == NULL || file_exists(name[6])) && file_exists(name[7]);
    if (ok) {
        host_log("VERSUS_REC stale journals: the ones with no replay beside them are deleted, at the root and in a set; "
                 "one beside its replay, one that is open and a file that is not a journal are left");
    }
    for (i = 0; i < 8; i++) {
        remove(name[i]);
    }
    return ok ? 1 : resync_fail("the cleaning of stale journals deleted or kept the wrong ones");
}

static int resync_fail(const char* why) {
    host_log("VERSUS_REC FAIL (resync): %s", why);
    return 0;
}

/* Match 1 is sealed from its journal: unchanged, it needs no point and the file stays as it is (MVC2R 1); with one
   input changed in the middle of the fight it needs some, the file becomes MVC2R 2 with them, and plays through with no
   mismatch. Match 2 goes through the seal's command line mode, which deletes the journal, and the sealed match 1
   through the playcheck's */
static int check_resync(char path[3][600]) {
    char jr[3][700], set_dir[600], log_path[700];
    uint8_t *before = NULL, *after = NULL;
    size_t before_len = 0, after_len = 0;
    MVC2R_FILE file;
    uint32_t x, start, mismatches, resyncs;
    int m, sealed, ok;

    for (m = 0; m < 3; m++) {
        journal_of(path[m], jr[m], sizeof jr[m]);
        if (!file_exists(jr[m])) {
            host_log("VERSUS_REC resync: no journal beside %s", path[m]);
            return resync_fail("a filed match has no journal beside it");
        }
    }
    host_log("VERSUS_REC resync: each of the three matches has its journal beside it");
    dir_of(path[0], set_dir, sizeof set_dir);
    snprintf(log_path, sizeof log_path, "%s/seal.log", set_dir);

    before = read_all(path[0], &before_len);
    sealed = replay_seal(path[0], jr[0]);
    after = read_all(path[0], &after_len);
    ok = sealed == 0 && same_bytes(before, before_len, after, after_len) && has_magic(path[0], 1);
    free(before);
    free(after);
    if (!ok) {
        host_log("VERSUS_REC resync: sealing the unchanged match returned %d", sealed);
        return resync_fail("sealing an unchanged match did not return 0 and leave the file as it was");
    }
    host_log("VERSUS_REC resync: the unchanged match sealed with 0 points and the file is as it was");

    mvc2r_init(&file);
    if (!mvc2r_load(&file, path[0])) {
        return resync_fail("cannot load match 1");
    }
    start = mvc2r_fight_start(&file);
    x = start + (file.hdr.duration_frames - start) / 2u;
    file.frames[x] = (uint32_t)net_pack_input(JVS_LEFT | JVS_B3) | ((uint32_t)net_pack_input(JVS_RIGHT | JVS_B6) << 16);
    ok = mvc2r_save(&file, path[0]);
    mvc2r_free(&file);
    if (!ok) {
        return resync_fail("cannot write the changed match 1");
    }
    keep_resync_pair(path[0], jr[0]);
    sealed = replay_seal(path[0], jr[0]);
    if (sealed < 1) {
        host_log("VERSUS_REC resync: sealing the changed match (input at frame %u) returned %d", x, sealed);
        return resync_fail("sealing a changed match found no point");
    }
    if (!has_magic(path[0], 2)) {
        return resync_fail("a sealed file with points is not MVC2R 2");
    }
    mvc2r_init(&file);
    if (!mvc2r_load(&file, path[0]) || file.resync_count != (uint32_t)sealed) {
        host_log("VERSUS_REC resync: sealed %d points, the file holds %u", sealed, file.resync_count);
        mvc2r_free(&file);
        return resync_fail("the sealed file does not hold the points sealing returned");
    }
    mvc2r_free(&file);
    host_log("VERSUS_REC resync: the changed match (input at frame %u) sealed with %d points, magic MVC2R 2", x, sealed);

    if (!replay_session_open(path[0])) {
        return resync_fail("the sealed match does not open");
    }
    while (pb_cur() < pb_frame_count() && pb_step(0, 0)) {
    }
    mismatches = pb_mismatches();
    resyncs = pb_resyncs();
    replay_session_close();
    if (mismatches != 0 || resyncs < 1) {
        host_log("VERSUS_REC resync: the sealed match played with %u mismatches and %u resyncs", mismatches, resyncs);
        return resync_fail("a sealed match did not play through with a resync and no mismatch");
    }
    host_log("VERSUS_REC resync: the sealed match plays through: mismatches=%u resyncs=%u", mismatches, resyncs);

    before = read_all(path[1], &before_len);
    if (replay_seal_cli(path[1], jr[1]) != 0 || file_exists(jr[1])) {
        free(before);
        return resync_fail("--replay-seal on an unchanged match did not succeed and delete the journal");
    }
    after = read_all(path[1], &after_len);
    ok = same_bytes(before, before_len, after, after_len);
    free(before);
    free(after);
    if (!ok) {
        return resync_fail("--replay-seal on an unchanged match changed the file");
    }
    if (replay_playcheck_cli(path[0]) != 0) {
        return resync_fail("--replay-playcheck of the sealed match failed");
    }
    host_log("VERSUS_REC resync: the seal's mode deleted the journal; the playcheck's mode passed");
    for (m = 0; m < 3; m++) {
        remove(jr[m]);
    }
    remove(log_path);
    return 1;
}

static int run_check(void);

/* the check's replays are filed under a folder of its own, removed when it passes */
int versus_rec_run_check_cli(void) {
    char root[600], set_dir[600], pair_dir[600];
    int rc;
    snprintf(root, sizeof root, "%s", host_config_path("versus_rec_check"));
    replay_store_set_root(root);
    rc = run_check();
    replay_store_set_root(NULL);
    if (rc == 0) {
        dir_of(V.path, set_dir, sizeof set_dir);      /* the last match's, the set's */
        dir_of(set_dir, pair_dir, sizeof pair_dir);
        RMDIR(set_dir);
        RMDIR(pair_dir);
        RMDIR(root);
    }
    return rc;
}

static int run_check(void) {
    const HOST_PROGRAM* prog = board_program();
    MVC2_MATCH_INFO mi;
    int f, m, ok = 1, fought[3] = { 0, 0, 0 };
    /* each player's answer after each match: both rematch; P1 character select and P2 rematch; P1 quit */
    static const int choice[3][2] = { { 0, 0 }, { 1, 0 }, { 2, -1 } };
    uint8_t live[MVC2R_CARRY_MAX], c[3][MVC2R_CARRY_MAX];
    uint32_t live_len, c_len[3] = { 0, 0, 0 }, kos[3] = { 0, 0, 0 }, after_len = 0;
    uint8_t after[MVC2R_CARRY_MAX];
    char path[3][600] = { "", "", "" };
    MVC2R_HEADER h[3];

    if (prog == NULL || prog->match == NULL) {
        host_log("VERSUS_REC FAIL: no match bridge (run the Dreamcast version)");
        return 1;
    }
    for (f = 0; f < 900 && !prog->match->is_ready(); f++) {     /* the game as it starts, not canonical */
        run_frame(0, 0);
    }
    prog->match->start_versus(0x5EEDu);
    for (f = 0; f < 120; f++) {
        HOST_INPUT in;
        memset(&in, 0, sizeof in);
        host_set_input(&in);
        naomi_run_frame();
    }
    if (!get_info(&mi) || !mi.has_home_mode || mi.home_mode != HOME_VERSUS_MODE || !mi.in_select || !mi.has_carry) {
        host_log("VERSUS_REC FAIL: not at a versus select (mode=%u select=%u carry=%u)", mi.home_mode, mi.in_select,
                 mi.has_carry);
        return 1;
    }
    /* as a player might have them: a 30-second round, and a record of 2 wins and 1 loss for side 0 */
    live_len = replay_carry_get(live, sizeof live);
    if (live_len < 1 + 64 + 10) {
        host_log("VERSUS_REC FAIL: the game gives no carried state (%u bytes)", live_len);
        return 1;
    }
    live[1 + 1] = 0;                    /* option_w.round_time: 30 seconds */
    CARRY_REC(live, 0, 0) = 2;
    CARRY_REC(live, 0, 1) = 1;
    CARRY_REC(live, 1, 0) = 1;
    CARRY_REC(live, 1, 1) = 2;
    replay_carry_apply(live, live_len);

    V.forced = 1;
    V.boots = 0;
    V.menu_boots = 0;
    rd_discard = 1;
    for (m = 0; m < 3 && ok; m++) {
        ok = play_match(choice[m][0], choice[m][1], m == 2, path[m], sizeof path[m], &fought[m]);
    }
    after_len = replay_carry_get(after, sizeof after);     /* the last select's result, kept by the game */
    if (ok) {
        for (f = 0; f < 5; f++) {       /* QUIT's way out, then the normal start to the mode menu */
            run_frame(0, 0);
        }
    }
    get_info(&mi);
    if (ok && (V.on || V.ready != NULL || V.menu_boots != 1 || mi.task_no != 3 || dc_vmu_is_netplay_locked() ||
               host_is_netplay_canonical())) {
        host_log("VERSUS_REC FAIL: QUIT did not end the session with a normal start to the menu (recording %d, "
                 "snapshot %d, menu starts %d, task %u, card locked %d, canonical %d)", V.on, V.ready != NULL,
                 V.menu_boots, mi.task_no, dc_vmu_is_netplay_locked(), host_is_netplay_canonical());
        ok = 0;
    }
    if (ok && !check_training()) {
        ok = 0;
    }
    versus_rec_stop();
    V.forced = 0;
    if (!ok) {
        return 1;
    }
    if (!fought[0] || !fought[1] || !fought[2]) {
        host_log("VERSUS_REC FAIL: a match never reached the fight (%d %d %d)", fought[0], fought[1], fought[2]);
        return 1;
    }
    if (V.boots != 1) {
        host_log("VERSUS_REC FAIL: %d canonical boots for three matches (want 1)", V.boots);
        return 1;
    }
    for (m = 0; m < 3; m++) {
        if (!load_hdr(path[m], &h[m]) || !resim(path[m], &kos[m], c[m], &c_len[m])) {
            return 1;
        }
        if (c_len[m] != live_len || c[m][2] != 0 || CARRY_GAMES(c[m], 0) != 3 + m || CARRY_GAMES(c[m], 1) != 3 + m) {
            host_log("VERSUS_REC FAIL: file %d does not carry the round time and the record (len=%u time=%u games "
                     "%u/%u, want %d)", m + 1, c_len[m], c_len[m] > 2 ? c[m][2] : 0, CARRY_GAMES(c[m], 0),
                     CARRY_GAMES(c[m], 1), 3 + m);
            return 1;
        }
    }
    if (CARRY_REC(c[0], 0, 0) != 2 || CARRY_REC(c[0], 0, 1) != 1) {
        host_log("VERSUS_REC FAIL: the first file's record is not the one set (%u-%u)", CARRY_REC(c[0], 0, 0),
                 CARRY_REC(c[0], 0, 1));
        return 1;
    }
    if (!same_teams(&h[0], &h[1])) {
        host_log("VERSUS_REC FAIL: the rematch's teams or stage differ (P1 %u/%u/%u vs %u/%u/%u, stage %u vs %u)",
                 h[0].teams[0][0].char_id, h[0].teams[0][1].char_id, h[0].teams[0][2].char_id,
                 h[1].teams[0][0].char_id, h[1].teams[0][1].char_id, h[1].teams[0][2].char_id, h[0].stage_no,
                 h[1].stage_no);
        return 1;
    }
    for (m = 0; m < 3; m++) {
        if (h[2].teams[1][m].char_id != h[1].teams[1][m].char_id || h[2].teams[1][m].color != h[1].teams[1][m].color) {
            host_log("VERSUS_REC FAIL: P2 answered REMATCH but their member %d changed (%u/%u to %u/%u)", m,
                     h[1].teams[1][m].char_id, h[1].teams[1][m].color, h[2].teams[1][m].char_id,
                     h[2].teams[1][m].color);
            return 1;
        }
    }
    /* the rematch section: kept, pending, two locks, then per player work six bytes, the handicap last */
    if (after_len != live_len || after[REMATCH_HANDICAP(1)] != c[2][REMATCH_HANDICAP(1)]) {
        host_log("VERSUS_REC FAIL: P2 answered REMATCH but their handicap changed (%u to %u)",
                 c[2][REMATCH_HANDICAP(1)], after_len ? after[REMATCH_HANDICAP(1)] : 0);
        return 1;
    }
    if (h[1].duration_frames >= h[0].duration_frames) {
        host_log("VERSUS_REC FAIL: the rematch (%u frames) is not shorter than the match with a select (%u)",
                 h[1].duration_frames, h[0].duration_frames);
        return 1;
    }
    for (m = 0; m < 3; m++) {
        host_log("VERSUS_REC: match %d P1 %u/%u/%u P2 %u/%u/%u colours %u/%u/%u", m + 1, h[m].teams[0][0].char_id,
                 h[m].teams[0][1].char_id, h[m].teams[0][2].char_id, h[m].teams[1][0].char_id,
                 h[m].teams[1][1].char_id, h[m].teams[1][2].char_id, h[m].teams[1][0].color, h[m].teams[1][1].color,
                 h[m].teams[1][2].color);
    }
    host_log("VERSUS_REC: P2 at the third: %u/%u/%u colours %u/%u/%u assists %u/%u/%u (at the second %u/%u/%u)",
             h[2].teams[1][0].char_id, h[2].teams[1][1].char_id, h[2].teams[1][2].char_id, h[2].teams[1][0].color,
             h[2].teams[1][1].color, h[2].teams[1][2].color, h[2].teams[1][0].assist_type,
             h[2].teams[1][1].assist_type, h[2].teams[1][2].assist_type, h[1].teams[1][0].assist_type,
             h[1].teams[1][1].assist_type, h[1].teams[1][2].assist_type);
    host_log("VERSUS_REC: P2's handicap %u before the locked select and %u after", c[2][REMATCH_HANDICAP(1)],
             after[REMATCH_HANDICAP(1)]);
    host_log("VERSUS_REC: KO chapters %u, %u, %u; frames %u, %u (rematch), %u; P1 record at the third %u-%u-%u",
             kos[0], kos[1], kos[2], h[0].duration_frames, h[1].duration_frames, h[2].duration_frames,
             CARRY_REC(c[2], 0, 0), CARRY_REC(c[2], 0, 1), CARRY_REC(c[2], 0, 2));
    if (kos[0] + kos[1] + kos[2] == 0) {
        host_log("VERSUS_REC FAIL: no KO was captured");
        return 1;
    }
    {
        char d0[600], d[600];
        dir_of(path[0], d0, sizeof d0);
        for (m = 1; m < 3; m++) {
            dir_of(path[m], d, sizeof d);
            if (strcmp(d, d0) != 0) {
                host_log("VERSUS_REC FAIL: match %d is filed in %s, not with the first in %s", m + 1, d, d0);
                return 1;
            }
        }
        dir_of(d0, d, sizeof d);
        if (strstr(d, " vs ") == NULL || strncmp(d0, replay_store_root(), strlen(replay_store_root())) != 0) {
            host_log("VERSUS_REC FAIL: the set's folder %s is not in a pair's folder of %s", d0, replay_store_root());
            return 1;
        }
        host_log("VERSUS_REC: the three matches are one set, filed in %s", d0);
    }
    if (!check_resync(path)) {
        return 1;
    }
    {
        char set_dir[600];
        dir_of(path[0], set_dir, sizeof set_dir);
        if (!check_stale_journals(set_dir)) {
            return 1;
        }
    }
    for (m = 0; m < 3; m++) {
        remove(path[m]);
    }
    host_log("VERSUS_REC PASS (one boot for three matches: both rematch, one rematch with the other at the select, "
             "quit; options and record carried; KOs captured; all re-simulate)");
    return 0;
}
