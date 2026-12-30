/*
 * Hyperdimension Neptunia (BLUS30701) -- title-specific hooks.
 *
 * main.cpp stays close to the ps3recomp project template; HLE additions and
 * overrides for this title belong here and in the hle_*.cpp files.
 */
#include "hle_common.h"

#include "input/cellKb.h"
#include "system/cellMsgDialog.h"

#include <stdint.h>
#include <stdio.h>

extern "C" {
int  ps3_hle_has(uint32_t nid);
void ps3_hle_register_ctx(uint32_t nid, const char* name, void (*fn)(ppu_context*));

void ps3_load_prx_modules(void);
void nep_register_hle_stubs(void);
}

using namespace nep;

/* Called once after the lifted function table is registered. A title that lifts
 * a real system PRX loads it here; every module is answered by HLE for now. */
extern "C" void ps3_load_prx_modules(void)
{
}

void nep::register_if_missing(uint32_t nid, const char* name, void (*fn)(ppu_context*))
{
    if (!ps3_hle_has(nid)) ps3_hle_register_ctx(nid, name, fn);
}

void nep::override_hle(uint32_t nid, const char* name, void (*fn)(ppu_context*))
{
    ps3_hle_register_ctx(nid, name, fn);
}

namespace {

/* The community server error that sceNpScore.c reports without a server. */
constexpr uint32_t kScoreErrorNoServer = 0x8002A1A1u;

/* cellFsFsync(s32 fd): a success answer for an SDK without its own handler. */
void fs_fsync(ppu_context* ctx)
{
    set_result(ctx, CELL_OK);
}

/* cellKbRead(u32 port_no, CellKbData* data) */
void kb_read(ppu_context* ctx)
{
    set_result(ctx, static_cast<uint32_t>(
        cellKbGetData(gpr32(ctx, 3), guest_ptr_arg<CellKbData>(gpr32(ctx, 4)))));
}

/* _cellGcmFunc15(CellGcmContextData* context)
 *
 * The purpose of this internal libgcm entry point is undocumented, the SDK has
 * no model of it, and the lifted code contains no direct call to it. */
void gcm_func15(ppu_context* ctx)
{
    static std::atomic_flag logged;
    if (first_time(logged))
        printf("[cellGcmSys] _cellGcmFunc15(context=0x%08X) ignored\n", gpr32(ctx, 3));
    set_result(ctx, CELL_OK);
}

/* cellSaveDataListDelete(setList, setBuf, funcList, funcDone, container, userdata)
 *
 * The delete list is a system dialog. Like the SDK's cellSaveDataDelete2, this
 * reports success without a dialog and leaves the save data in place. */
void save_data_list_delete(ppu_context* ctx)
{
    static std::atomic_flag logged;
    if (first_time(logged))
        printf("[cellSaveData] ListDelete() -> CELL_OK, nothing deleted\n");
    set_result(ctx, CELL_OK);
}

/* sceNpTrophyAbortHandle(SceNpTrophyHandle handle)
 *
 * Trophy calls complete synchronously, so there is never one to abort. */
void np_trophy_abort_handle(ppu_context* ctx)
{
    static std::atomic_flag logged;
    if (first_time(logged))
        printf("[sceNpTrophy] AbortHandle(handle=%u)\n", gpr32(ctx, 3));
    set_result(ctx, CELL_OK);
}

/* The synchronous sceNpScoreGet* requests fail as they do in sceNpScore.c when
 * no server is connected. The current SDK already provides both ranking calls. */
void np_score_offline(ppu_context* ctx)
{
    set_result(ctx, kScoreErrorNoServer);
}

/* cellMsgDialogOpenErrorCode(u32 errorCode, CellMsgDialogCallback callback,
 *     void* userdata, void* extParam)
 *
 * This is an error dialog with an OK button and a system-supplied message.
 * Open2 queues the callback, which the title waits for. */
void msg_dialog_open_error_code(ppu_context* ctx)
{
    const auto callback = reinterpret_cast<CellMsgDialogCallback>(
        static_cast<uintptr_t>(gpr32(ctx, 4)));

    printf("[cellMsgDialog] OpenErrorCode(0x%08X)\n", gpr32(ctx, 3));
    set_result(ctx, static_cast<uint32_t>(cellMsgDialogOpen2(
        CELL_MSGDIALOG_TYPE_SE_TYPE_ERROR | CELL_MSGDIALOG_TYPE_BUTTON_TYPE_OK,
        nullptr, callback, guest_ptr_arg<void>(gpr32(ctx, 5)),
        guest_ptr_arg<void>(gpr32(ctx, 6)))));
}

/* cellOskDialogSetKeyLayoutOption(u32 option): accepted and unused, like the
 * SDK's other keyboard layout setters. */
void osk_dialog_set_key_layout_option(ppu_context* ctx)
{
    static std::atomic_flag logged;
    if (first_time(logged))
        printf("[cellOskDialog] SetKeyLayoutOption(%u)\n", gpr32(ctx, 3));
    set_result(ctx, CELL_OK);
}

}  // namespace

/* Called after the SDK has registered its own handlers, which win except for
 * the cellFont functions that hle_font.cpp overrides explicitly.
 *
 * Other unregistered imports are left alone on purpose: the runtime reports
 * each one once ("[hle] UNRESOLVED NID ...") with its arguments, and that log
 * decides what is implemented next. */
extern "C" void nep_register_hle_stubs(void)
{
    register_font_hle();
    register_fs_stream_hle();
    register_l10n_hle();

    register_if_missing(0x967A162Bu, "cellFsFsync", fs_fsync);
    register_if_missing(0xFF0A21B7u, "cellKbRead", kb_read);
    register_if_missing(0x3A33C1FDu, "_cellGcmFunc15", gcm_func15);
    register_if_missing(0x27CB8BC2u, "cellSaveDataListDelete", save_data_list_delete);
    register_if_missing(0x48BD97C7u, "sceNpTrophyAbortHandle", np_trophy_abort_handle);
    register_if_missing(0x05D65DFFu, "sceNpScoreGetRankingByNpId", np_score_offline);
    register_if_missing(0xF4E0F607u, "sceNpScoreGetBoardInfo", np_score_offline);
    register_if_missing(0xFBC82301u, "sceNpScoreGetRankingByRange", np_score_offline);
    register_if_missing(0x3E22CB4Bu, "cellMsgDialogOpenErrorCode", msg_dialog_open_error_code);
    register_if_missing(0xB53C54FAu, "cellOskDialogSetKeyLayoutOption",
                        osk_dialog_set_key_layout_option);
}
