/* What the features this port leaves out answer when they are off, where that is not 0 (link.py's quiet stubs return
   0). Each value is what the PC port's own function returns with the feature unused; its file is named. */
#include <stdint.h>
#include "port_storm.h"
#include "battle/tag_options.h"

/* gs/net.c, gs/net_lobby.c: no online session */
int Port_NetView(void) { return -1; }           /* no side of one's own */
int Port_NetLobbyOwnerSide(void) { return -1; }
int Port_NetSpeedMilli(void) { return 1000; }
int Port_RankedTeamLimit(void) { return 5; }    /* fighters in a team: at most, at least */
int Port_RankedTeamMin(void) { return 1; }
int Port_CellGamesStartHp(int side) { (void)side; return 100; } /* percent */

/* gs/tag_hud.cpp: its options as they come (whether the game's own gauges are drawn is one of them) */
int Port_TagOption(int i) { return i >= 0 && i < TAG_OPT_COUNT ? tagOptionInfo[i].initial : 0; }

/* gs/tag_net.c, gs/stage_scale.cpp: no Tag Team */
int TagNet_MemberPresent(int member) { (void)member; return 1; }
int Port_TagStageScale(void *file, int capacity, int percent) { (void)file; (void)capacity; (void)percent; return 100; }
int Port_TagStagePan(int stage, int fallback) { (void)stage; return fallback; }

/* mods_game.c: no script mods */
int Port_ModsCamZoom(int side) { (void)side; return 1000; }

/* gs/ui_text_translate.c: no translation, the text is the disc's */
const uint16_t *UiText_TranslateString(const uint16_t *text) { return text; }
const uint16_t *UiText_TranslateLine(const uint32_t *table, int line, const uint16_t *text) { (void)table; (void)line; return text; }

/* plat_mods.c: no mods, no added fighters. Its own file cannot be linked: 15 MB of tables for the mod editor. */
enum { MODEL_FILE = 0x590, FACE_FILE = 0x2F9, DATA_FILE = 8, KIND_FACE = 11 }; /* as there */
/* which of the disc's files a fighter's model, gauge face or data is */
int Port_SkinFile(int chara, int code, int kind, int variant) {
    switch (kind) {
    case 0: return MODEL_FILE + chara * 10 + (code >= 8 ? (code - 8) & 3 : code) + (variant ? 4 : 0);
    case 8: case 9: return MODEL_FILE + chara * 10 + kind;
    case 10: return FACE_FILE + chara;
    default: return DATA_FILE + chara * 2 + (kind - KIND_FACE);
    }
}
int Port_CharaOfFile(int id) { return (id - MODEL_FILE) / 10; }
int Port_FormSkin(uint32_t param, int kind, int index) { (void)param; (void)kind; (void)index; return -1; }
int Port_FighterMoveFx(int chara, int slot) { (void)chara; (void)slot; return -1; }
int Port_SkinVoice(int chara, int code) { (void)code; return chara; }
int Port_SkinVoiceOf(int player, int chara) { (void)player; return chara; }
int Port_SkinItems(int code, uint32_t outAddr) {
    int32_t *out = (int32_t *)outAddr;
    (void)code;
    out[0] = out[1] = out[2] = out[3] = 0;
    return 0;
}
int Port_SkinCostumes(int skin) { (void)skin; return 1; }
int Port_WarriorViewScale(int i) { (void)i; return 100; }
int Port_ModRefAt(int j, int skip) { (void)j; (void)skip; return -1; }

/* For input.c: whether a menu is what the buttons act on: outside a fight, before it, after it, or with it paused. */
extern int gPortInMenus, Port_BattleSeqState(void); /* headless.c */
extern int BtlMenu_IsActive(void); /* src/battle/hud_0_b.c: the pause menu. (Not the battle work's flags: the game's
                                      headers write u64 as long, which only build_game.py's sources get 8 bytes for.) */
int Port_ButtonsForMenu(void) {
    return gPortInMenus || Port_BattleSeqState() != 3 || BtlMenu_IsActive();
}

/* gs/storm_snd.c: the thunderstorm (rain, lightning) has its state but never starts */
PortStormState *PortStorm_State(void) {
    static PortStormState storm;
    return &storm;
}
