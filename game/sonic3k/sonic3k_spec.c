/*
 * sonic3k_spec.c â€” GameSpec for Sonic 3 & Knuckles (S&K locked-on combined ROM, 1994).
 *
 * ROM layout:  S&K occupies $000000-$1FFFFF; Sonic 3 mapped at $200000-$3FFFFF.
 * VBlank/HBlank: vectors point to RAM trampolines installed at boot ($000304).
 *   VBlank ISR (VInt) = $000492 (one NOP + movem + dispatch)
 *   HBlank ISR (HInt) = $000D0C (JmpTo_HInt -> RAM-installed handler)
 * Main game loop (GameLoop) = $0003C4.
 *
 * All addresses verified against skdisasm sonic3k.constants.asm and sonic3k.lst.
 */
#include "game_spec.h"
#include "genesis_runtime.h"
#include "sim_step.h"
#include "sonic/frame_data.h"
#include "sonic3_video.h"
#include "sonic3_knuckles_army.h"
#include "sonic3_mods.h"
#include "sonic3_gameplay.h"
#include "sonic3_kos.h"
#include "sonic3_state.h"
#include "sonic3_state_build.h"
#include "sonic3_sound_driver.h"
#include "trilogy.h"
#include "stage_pack.h"

#include <stddef.h>
#include <string.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>

/* Installed Sega Classics Steam dump: identical supported code/data except
 * locked-on S3's region header at $2001F0 ('J' rather than 'U'). Keep the
 * original file and its distinct replay identity; no in-place ROM edits. */
static const GameRomAlias s3k_rom_aliases[] = {
    { "Sonic 3 & Knuckles (Sega Classics Steam)", 0x0C06AA82u },
};

#if OWN_BACKEND
#include "backend_decls.h"   /* own decls â€” native builds have no clownmdemu paths */
#else
#include "clownmdemu.h"
#endif

#if !OWN_BACKEND
extern ClownMDEmu g_clownmdemu;
#endif

/* ---- Recompiled entry points (actual World ROM addresses) ---- */
extern void func_000206(void);  /* EntryPoint   ($000206) */
extern void func_000584(void);  /* VInt         ($000584) */
extern void func_000D0C(void);  /* JmpTo_HInt   ($000D0C) */
extern void func_000D10(void);  /* HInt         ($000D10) */

#include "sonic3k_instruction.h"

extern void tri_obj_vblank(void);
static void s3k_call_entry_point(void) { s3_sound_post_reset(); s3_restoration_post_reset(); trilogy_init(); s3_army_init(); recomp_call_addr(0x000206u); }
static void s3k_call_vblank(void)      { s3_sound_vblank(); s3_video_vblank(); s3_army_vblank(); recomp_call_addr(0x000584u); s3_sound_player_frame(genesis_sim_pad(0)); if (tri_bank_loaded()) tri_obj_vblank(); }
static void s3k_load_settings(const char *path) { s3_mods_load(path, "sonic3k"); s3_gameplay_load(path,"sonic3k"); s3_sound_load(path,"sonic3k"); s3_restoration_settings(path,"sonic3k"); s3_stage_pack_load(path); }
static const struct RecompLauncherCModProvider *s3k_mods(const struct RecompLauncherCModProvider *base)
{ return s3_stage_pack_mods(s3_sound_mods(s3_restoration_mods(s3_gameplay_mods(s3_mods(base))))); }
static int s3k_netplay_allowed(void) { return s3_sound_netplay_allowed() && s3_restoration_netplay_allowed() && !s3_stage_pack_enabled && s3_mods_netplay_allowed() && s3_gameplay_netplay_allowed(); }
static void s3k_call_hblank(void)      { recomp_call_addr(0x000D0Cu); }

/* ---- 68K work-RAM accessors ---- */

#if OWN_BACKEND
extern uint8_t g_ram[0x10000];   /* authoritative own-backend WRAM */
static uint8_t s3k_read8(uint32_t addr) {
    return g_ram[addr & 0xFFFF];
}

static uint16_t s3k_read16(uint32_t addr) {
    uint16_t off = (uint16_t)(addr & 0xFFFF);
    return (uint16_t)(((uint16_t)g_ram[off] << 8) | g_ram[(uint16_t)(off + 1)]);
}
#else
static uint8_t s3k_read8(uint32_t addr) {
    uint16_t off = (uint16_t)(addr & 0xFFFF);
    uint16_t w   = g_clownmdemu.state.m68k.ram[off / 2];
    return (off & 1) ? (uint8_t)(w & 0xFF) : (uint8_t)(w >> 8);
}

static uint16_t s3k_read16(uint32_t addr) {
    uint16_t off = (uint16_t)(addr & 0xFFFF);
    return g_clownmdemu.state.m68k.ram[off / 2];
}
#endif

static uint32_t s3k_read32(uint32_t addr) {
    return ((uint32_t)s3k_read16(addr) << 16) | (uint32_t)s3k_read16(addr + 2);
}

/* ---- S3K RAM offsets (relative to $FF0000) ---- */
#define S3K_GAME_MODE       0xF600  /* Game_mode */
#define S3K_VINT_ROUTINE    0xF62A  /* V_int_routine */
#define S3K_CTRL_1_HELD     0xF604  /* Ctrl_1_held */
#define S3K_CTRL_1_PRESS    0xF605  /* Ctrl_1_pressed */
#define S3K_CAMERA_X_POS    0xEE78  /* Camera_X_pos */
#define S3K_VINT_RUNCOUNT   0xFE0C  /* V_int_run_count (longword) */

#define S3K_OBJECT_BASE     0xB000  /* Player_1 / Object_RAM start */
#define S3K_OBJECT_SIZE     0x4A    /* per object_size in constants.asm */
#define S3K_OBJECT_COUNT    110     /* 110 object slots per constants.asm */

/* object field offsets (from sonic3k.constants.asm) */
#define S3K_OBJ_CODE        0x00
#define S3K_OBJ_X_POS       0x10
#define S3K_OBJ_Y_POS       0x14
#define S3K_OBJ_X_VEL       0x18
#define S3K_OBJ_Y_VEL       0x1A
#define S3K_OBJ_GROUND_VEL  0x1C
#define S3K_OBJ_ROUTINE     0x05
#define S3K_OBJ_STATUS      0x2A
#define S3K_OBJ_ANGLE       0x26
#define S3K_OBJ_CHAR_ID     0x38  /* character_id: 0=Sonic,1=Tails,2=Knuckles */

void cmd_send_response(const char *json);
void cmd_send_err(int id, const char *msg);

static void s3k_fill_frame_record(uint8_t game_data[256]) {
    SonicFrameData *sd = (SonicFrameData *)game_data;
    memset(sd, 0, sizeof(*sd));
    sd->version            = SONIC_FRAME_DATA_VERSION;
    sd->game_mode          = s3k_read8 (S3K_GAME_MODE);
    sd->vblank_flag        = s3k_read8 (S3K_VINT_ROUTINE);
    sd->joy_held           = s3k_read8 (S3K_CTRL_1_HELD);
    sd->joy_press          = s3k_read8 (S3K_CTRL_1_PRESS);
    sd->scroll_x           = s3k_read16(S3K_CAMERA_X_POS);
    sd->sonic_x            = s3k_read16(S3K_OBJECT_BASE + S3K_OBJ_X_POS);
    sd->sonic_y            = s3k_read16(S3K_OBJECT_BASE + S3K_OBJ_Y_POS);
    sd->sonic_xvel         = (int16_t)s3k_read16(S3K_OBJECT_BASE + S3K_OBJ_X_VEL);
    sd->sonic_yvel         = (int16_t)s3k_read16(S3K_OBJECT_BASE + S3K_OBJ_Y_VEL);
    sd->sonic_inertia      = (int16_t)s3k_read16(S3K_OBJECT_BASE + S3K_OBJ_GROUND_VEL);
    sd->sonic_routine      = s3k_read8 (S3K_OBJECT_BASE + S3K_OBJ_ROUTINE);
    sd->sonic_status       = s3k_read8 (S3K_OBJECT_BASE + S3K_OBJ_STATUS);
    sd->sonic_angle        = s3k_read8 (S3K_OBJECT_BASE + S3K_OBJ_ANGLE);
    sd->sonic_obj_id       = s3k_read8 (S3K_OBJECT_BASE + S3K_OBJ_CHAR_ID);
    sd->internal_frame_ctr = s3k_read32(S3K_VINT_RUNCOUNT);
}

static int s3k_json_get_int(const char *json, const char *key, int def) {
    char pat[64];
    snprintf(pat, sizeof(pat), "\"%s\"", key);
    const char *p = strstr(json, pat);
    if (!p) return def;
    p += strlen(pat);
    while (*p == ' ' || *p == ':') p++;
    if (*p == '-' || (*p >= '0' && *p <= '9')) return atoi(p);
    return def;
}

static void s3k_cmd_state(int id, const char *json) {
    (void)json;
    char buf[768];
    snprintf(buf, sizeof(buf),
        "{\"id\":%d,\"ok\":true,"
        "\"x\":%u,\"y\":%u,\"xvel\":%d,\"yvel\":%d,"
        "\"ground_vel\":%d,\"routine\":%u,\"status\":%u,"
        "\"angle\":%u,\"char_id\":%u,\"game_mode\":%u,"
        "\"joy_held\":%u,\"joy_press\":%u,"
        "\"vint_routine\":%u,\"internal_frame\":%u,"
        "\"camera_x\":%u}",
        id,
        (uint32_t)s3k_read16(S3K_OBJECT_BASE + S3K_OBJ_X_POS),
        (uint32_t)s3k_read16(S3K_OBJECT_BASE + S3K_OBJ_Y_POS),
        (int)(int16_t)s3k_read16(S3K_OBJECT_BASE + S3K_OBJ_X_VEL),
        (int)(int16_t)s3k_read16(S3K_OBJECT_BASE + S3K_OBJ_Y_VEL),
        (int)(int16_t)s3k_read16(S3K_OBJECT_BASE + S3K_OBJ_GROUND_VEL),
        (uint32_t)s3k_read8(S3K_OBJECT_BASE + S3K_OBJ_ROUTINE),
        (uint32_t)s3k_read8(S3K_OBJECT_BASE + S3K_OBJ_STATUS),
        (uint32_t)s3k_read8(S3K_OBJECT_BASE + S3K_OBJ_ANGLE),
        (uint32_t)s3k_read8(S3K_OBJECT_BASE + S3K_OBJ_CHAR_ID),
        (uint32_t)s3k_read8(S3K_GAME_MODE),
        (uint32_t)s3k_read8(S3K_CTRL_1_HELD),
        (uint32_t)s3k_read8(S3K_CTRL_1_PRESS),
        (uint32_t)s3k_read8(S3K_VINT_ROUTINE),
        (uint32_t)s3k_read32(S3K_VINT_RUNCOUNT),
        (uint32_t)s3k_read16(S3K_CAMERA_X_POS));
    cmd_send_response(buf);
}

static void s3k_cmd_object_table(int id, const char *json) {
    int max_objs = s3k_json_get_int(json, "count", 64);
    if (max_objs < 0) max_objs = 0;
    if (max_objs > S3K_OBJECT_COUNT) max_objs = S3K_OBJECT_COUNT;

    size_t cap = (size_t)max_objs * 256 + 256;
    char *buf = (char *)malloc(cap);
    if (!buf) { cmd_send_err(id, "alloc failed"); return; }

    int pos = snprintf(buf, cap, "{\"id\":%d,\"ok\":true,\"objects\":[", id);
    int first = 1;
    for (int i = 0; i < max_objs; i++) {
        uint32_t base = S3K_OBJECT_BASE + (uint32_t)i * S3K_OBJECT_SIZE;
        uint32_t code = s3k_read32(base + S3K_OBJ_CODE);
        if (code == 0) continue;
        if (!first) buf[pos++] = ',';
        first = 0;
        pos += snprintf(buf + pos, cap - (size_t)pos,
            "{\"slot\":%d,\"code\":\"$%06X\",\"x\":%u,\"y\":%u,"
            "\"xvel\":%d,\"yvel\":%d,\"routine\":%u,\"status\":%u}",
            i, code,
            (uint32_t)s3k_read16(base + S3K_OBJ_X_POS),
            (uint32_t)s3k_read16(base + S3K_OBJ_Y_POS),
            (int)(int16_t)s3k_read16(base + S3K_OBJ_X_VEL),
            (int)(int16_t)s3k_read16(base + S3K_OBJ_Y_VEL),
            (uint32_t)s3k_read8(base + S3K_OBJ_ROUTINE),
            (uint32_t)s3k_read8(base + S3K_OBJ_STATUS));
        if ((size_t)pos > cap - 512) {
            cap *= 2;
            char *nb = (char *)realloc(buf, cap);
            if (!nb) { free(buf); return; }
            buf = nb;
        }
    }
    snprintf(buf + pos, cap - (size_t)pos, "]}");
    cmd_send_response(buf);
    free(buf);
}

static const GameDebugCommand s3k_commands[] = {
    { "custom_video", s3_video_command },
    { "custom_sound", s3_sound_command },
    { "sonic_state",  s3k_cmd_state },
    { "object_table", s3k_cmd_object_table },
    { "knuckles_army", s3_army_command },
};

static void gameplay_frame(uint64_t frame) { (void)frame; s3_gameplay_apply(g_ram); }
static int s3k_game_instruction(uint32_t pc)
{
    if (pc == 0x30706) {
        /* The small fan shares its on-screen flag with its audible range.
         * Keep the original horizontal range during the Hydrocity Act 1 drop. */
        if (s3_video_canvas_width() > 320 && s3k_read16(0xFFFE10) == 0x0100) {
            uint32_t fan = 0xFF0000 | (g_cpu.A[0] & 0xFFFF);
            int x = (int16_t)(s3k_read16(fan + S3K_OBJ_X_POS) - s3k_read16(0xFFEE80));
            int radius = s3k_read8(fan + 7);
            if (x + radius < 0 || x - radius >= 320) {
                recomp_tail_call(0x3070C);
                return 1;
            }
        }
        return 0;
    }
    return s3k_instruction(pc);
}

static int sound_dispatch(uint32_t pc) { return s3_sound_dispatch_miss(pc) || trilogy_dispatch(pc); }
const GameSpec g_game_spec = {
    .state_build_id         = SONIC3_STATE_BUILD_ID,
    .rb_state_save          = s3_rb_state_save,
    .rb_state_load          = s3_rb_state_load,
    .state_size             = s3_state_size,
    .state_save             = s3_state_save,
    .state_load             = s3_state_load,
    .call_resume            = s3_state_call_resume,
    .state_at_boundary      = s3_state_at_boundary,
    .save_resume_pc         = s3_state_resume_pc,
    .video                  = &sonic3_video,
    .video_default          = "fit",
    .instruction_hook       = s3k_game_instruction,
    .main_cpu_divisor       = s3_sk_main_cpu_divisor,
    /* Seats 2-4 can take over the first Knuckles & Knuckles extras; seat 2
     * still drives native Tails in Sonic & Tails games. */
    .logical_players        = 4,
    .load_settings          = s3k_load_settings,
    .mods                   = s3k_mods,
    .netplay_allowed        = s3k_netplay_allowed,
    .state_unavailable_reason = s3_stage_pack_state_reason,
    .sram_loaded           = tri_save_sram_loaded,
    .sram_flushed          = tri_save_sram_flushed,
    .feedback_context      = tri_save_feedback_context,
    .display_name           = "Sonic 3 & Knuckles",
    .short_name             = "Sonic3K",
    .boxart                 = "boxart-sonic3k.tga",

    /* Raw supported S&K+S3 lock-on image, also required by the converters.
     * CRC32 fingerprints the complete file, independently of the cartridge's
     * internal checksum. Supply it to both the launcher and runtime. */
    .expected_rom_crc32     = 0x63522553u,
    .expected_rom_size      = 0x400000u,   /* 4 MB combined cart */
    .rom_aliases            = s3k_rom_aliases,
    .num_rom_aliases        = sizeof(s3k_rom_aliases) / sizeof(s3k_rom_aliases[0]),

    /* Battery SRAM is a lock-on feature: the combined cart's header is S&K's
     * (CartRAM_Type = "No SRAM"), but the board saves at $200001-$203FFF (odd
     * bytes, gated by $A130F1), overlapping the locked-on Sonic 3 bank.
     * sonic3k.constants.asm: SRAM_access_flag=$A130F1, phase $200001. */
    .sram_start             = 0x200001u,
    .sram_end               = 0x203FFFu,
    .sram_legacy_size       = 0x400u,

    .call_entry_point       = s3k_call_entry_point,
    .call_vblank            = s3k_call_vblank,
    .call_hblank            = s3k_call_hblank,
    .resume_main_loop_pc    = 0x0004B6u,   /* GameLoop (S&K master, World ROM) â€” save-state fiber restart */
    .dispatch_main_loop_pc  = 0x0004B6u,   /* GameLoop (actual World ROM addr) */
    .call_periodic          = NULL,

    .prepare_original_image = s3_kos_prepare_original_image,
    .on_post_reset          = s3_sound_post_reset,
    .on_frame_pre           = gameplay_frame,
    .on_frame_post          = NULL,
    .on_hblank              = NULL,

    .handle_arg             = NULL,
    .arg_usage              = NULL,
    .dispatch_override      = sound_dispatch,

    .fill_frame_record      = s3k_fill_frame_record,
    .frame_record_version   = SONIC_FRAME_DATA_VERSION,
    .frame_data_namespace   = "sonic",
    .frame_data_fields      = sonic_frame_fields,
    .num_frame_data_fields  = SONIC_FRAME_FIELD_COUNT,

    .commands               = s3k_commands,
    .command_count          = (int)(sizeof(s3k_commands) / sizeof(s3k_commands[0])),

};
