//------------------------------------------------------------------------------
//  filedialog-sapp.c
//
//  Simple sokol_filedialog.h example.
//------------------------------------------------------------------------------
#include "sokol_app.h"
#include "sokol_gfx.h"
#include "sokol_log.h"
#include "sokol_glue.h"
#define SOKOL_FILEDIALOG_IMPL
#include "sokol_filedialog.h"
#include "cimgui.h"
#define SOKOL_IMGUI_IMPL
#include "sokol_imgui.h"
#include <stdarg.h>
#include <stdio.h>  // snprintf
#include <string.h> // strlen

#define MAX_TEXT_SIZE (1024 * 1024)

static struct {
    // debug visualization state
    struct {
        bool load_response_valid;
        bool save_response_valid;
        sfdlg_load_response_t load_response;
        sfdlg_save_response_t save_response;
        char load_path[SFDLG_MAX_PATH_LENGTH];
        char save_path[SFDLG_MAX_PATH_LENGTH];
    } dbg;
    // last log message
    struct {
        uint32_t count;
        char msg[256];
    } log;
    // the text input field buffer
    char text_buffer[MAX_TEXT_SIZE];
} state;

static void ui_save(bool quick_save);
static void ui_load(void);
static const char* err_to_str(sfdlg_error_t err);

static void init(void) {
    sg_setup(&(sg_desc){
        .environment = sglue_environment(),
        .logger.func = slog_func,
    });
    simgui_setup(&(simgui_desc_t){
        .logger.func = slog_func,
    });
    sfdlg_setup(&(sfdlg_desc_t){
        .logger.func = slog_func,
    });
    snprintf(state.text_buffer, sizeof(state.text_buffer), "%s\n", "Hello World!");
}

static void frame(void) {
    // must be called frequently to pump async actions in sokol-filedialog
    sfdlg_dowork();

    simgui_new_frame(&(simgui_frame_desc_t){
        .width = sapp_width(),
        .height = sapp_height(),
        .dpi_scale = sapp_dpi_scale(),
        .delta_time = sapp_frame_duration(),
    });

    const ImGuiViewport* vp = igGetMainViewport();
    igSetNextWindowPos(vp->WorkPos, ImGuiCond_Always);
    igSetNextWindowSize(vp->WorkSize, ImGuiCond_Always);
    const ImGuiWindowFlags win_flags =
        ImGuiWindowFlags_NoDecoration |
        ImGuiWindowFlags_NoMove |
        ImGuiWindowFlags_NoSavedSettings |
        ImGuiWindowFlags_NoBringToFrontOnFocus;
    if (igBegin("main", 0, win_flags)) {
        if (igButton("Save As...")) {
            ui_save(false);
        }
        igSameLine();
        if (igButton("Save")) {
            ui_save(true);
        }
        igSameLine();
        if (igButton("Load...")) {
            ui_load();
        }
        igText(
            "\nNOTE: the standard load/save hotkeys are not implemented or 'overloaded' in this sample.\n"
            "E.g. when running in browser, those hotkeys activate the browser's load/save feature!\n "
        );
        // text edit field in its own child
        const float w = igGetContentRegionAvail().x * 0.667f;
        const float h = -igGetTextLineHeightWithSpacing();
        igBeginChild("##edit", (ImVec2){w, h}, ImGuiChildFlags_ResizeX, ImGuiWindowFlags_None);
        igInputTextMultilineEx("##text", state.text_buffer, sizeof(state.text_buffer),
            (ImVec2){-FLT_MIN, -FLT_MIN}, ImGuiInputTextFlags_None, 0, 0);
        igEndChild();
        igSameLine();
        igBeginChild("##status", (ImVec2){0, h}, ImGuiChildFlags_Borders, ImGuiWindowFlags_None);
        if (state.dbg.load_response_valid) {
            const sfdlg_load_response_t* res = &state.dbg.load_response;
            igText("Load callback called with:");
            igText("\nsfdlg_load_response_t {");
            igText("  .success = %s,", res->success ? "true":"false");
            igText("  .failed = %s,", res->failed ? "true":"false");
            igText("  .cancelled = %s,", res->cancelled ? "true":"false");
            igText("  .error_code = %s,", err_to_str(res->error_code));
            igText("  .path = \"%s\",", res->path);
            igText("  .data = {\n    .ptr = ...,\n    .size = %zu,\n  },", res->data.size);
            igText("  .user_data = %p,", res->user_data);
            igText("}");
        }
        if (state.dbg.save_response_valid) {
            const sfdlg_save_response_t* res = &state.dbg.save_response;
            igText("Save callback called with:");
            igText("\nsfdlg_save_response_t {");
            igText("  .success = %s,", res->success ? "true":"false");
            igText("  .failed = %s,", res->failed ? "true":"false");
            igText("  .cancelled = %s,", res->cancelled ? "true":"false");
            igText("  .error_code = %s,", err_to_str(res->error_code));
            igText("  .path = \"%s\",", res->path);
            igText("  .user_data = %p,", res->user_data);
            igText("}");
        }
        igEndChild();
        if (state.log.count > 0) {
            igPushStyleColor(ImGuiCol_Text, 0xFF00FFFF);
            igText("%d: %s", (int)state.log.count, state.log.msg);
            igPopStyleColor();
        }
    }
    igEnd();

    simgui_flush();
    sg_begin_pass(&(sg_pass){ .swapchain = sglue_swapchain() });
    simgui_draw();
    sg_end_pass();
    sg_commit();
}

static void ui_log(const char* fmt, ...) {
    va_list args;
    va_start(args, fmt);
    vsnprintf(state.log.msg, sizeof(state.log.msg), fmt, args);
    va_end(args);
    state.log.count += 1;
}

static const char* err_to_str(sfdlg_error_t err) {
    switch (err) {
        case SFDLG_ERROR_NONE: return "NONE"; break;
        case SFDLG_ERROR_CANCELLED: return "CANCELLED"; break;
        case SFDLG_ERROR_NOT_SUPPORTED: return "NOT_SUPPORTED"; break;
        case SFDLG_ERROR_NO_USER_ACTIVATION: return "NO_USER_ACTIVATION"; break;
        case SFDLG_ERROR_DIALOG_FAILED: return "DIALOG_FAILED"; break;
        case SFDLG_ERROR_PATH_TOO_LONG: return "PATH_TOO_LONG"; break;
        case SFDLG_ERROR_FILE_NOT_FOUND: return "FILE_NOT_FOUND"; break;
        case SFDLG_ERROR_READ_FAILED: return "READ_FAILED"; break;
        case SFDLG_ERROR_WRITE_FAILED: return "WRITE_FAILED"; break;
        case SFDLG_ERROR_FILE_TOO_BIG: return "FILE_TOO_BIG"; break;
        default: return "???";
    }
}

// the save callback is mostly useful to check for errors
static void save_cb(const sfdlg_save_response_t* response) {
    if (response->success) {
        ui_log("[info] Saved to %s", response->path);
    } else if (response->cancelled) {
        ui_log("[warn] Save dialog was cancelled");
    } else if (response->failed) {
        ui_log("[error] Saving failed with: %s", err_to_str(response->error_code));
    } else {
        // shouldn't actually happen
        ui_log("[error] Can't happen");
    }
    // store response for UI visualization
    state.dbg.save_response_valid = true;
    state.dbg.save_response = *response;
    assert(response->path);
    snprintf(state.dbg.save_path, sizeof(state.dbg.save_path), "%s", response->path);
    state.dbg.save_response.path = state.dbg.save_path;
}

// the load callback receives the loaded data or errors
static void load_cb(const sfdlg_load_response_t* response) {
    if (response->success) {
        // NOTE: sokol_filedialog.h will automatically add a
        // trailing zero (which is *not* included in data.size)
        snprintf(state.text_buffer, sizeof(state.text_buffer), "%s", (const char*)response->data.ptr);
        ui_log("[info] Loaded from %s", response->path);
    } else if (response->cancelled) {
        ui_log("[warn] Load dialog was cancelled");
    } else if (response->failed) {
        ui_log("[error] Loading failed with: %s", err_to_str(response->error_code));
    } else {
        // shouldn't actually happen
        ui_log("[error] Can't happen");
    }
    // store response for UI visualization
    state.dbg.load_response_valid = true;
    state.dbg.load_response = *response;
    state.dbg.load_response.data.ptr = 0;
    assert(response->path);
    snprintf(state.dbg.load_path, sizeof(state.dbg.load_path), "%s", response->path);
    state.dbg.load_response.path = state.dbg.load_path;
}

// kick off the save action, quick_save=true saves to the last selected path
// NOTE: Firefox and Safari don't have a file dialog for save actions, instead this will simply do a 'download'
static void ui_save(bool quick_save) {
    bool res = sfdlg_save(&(sfdlg_save_desc_t){
        .parent_window = sapp_get_platform_window(),
        .title = "Save Text...",
        .quick_save = quick_save,
        .default_name = "filedialog-sapp.txt",
        .callback = save_cb,
        // save without trailing zero
        .data = {
            .ptr = state.text_buffer,
            .size = strlen(state.text_buffer),
        },
        .user_data = (void*)(uintptr_t)0xABADCAFE,
    });
    if (!res) {
        ui_log("[error] sokol-filedialog is busy");
    }
    state.dbg.load_response_valid = false;
    state.dbg.save_response_valid = false;
}

static void ui_load(void) {
    bool res = sfdlg_load(&(sfdlg_load_desc_t){
        .parent_window = sapp_get_platform_window(),
        .title = "Load Text...",
        .max_size = sizeof(state.text_buffer) - 1,
        .callback = load_cb,
        .user_data = (void*)(uintptr_t)0xDEADBEEF,
    });
    if (!res) {
        ui_log("[error] sokol-filedialog is busy");
    }
    state.dbg.load_response_valid = false;
    state.dbg.save_response_valid = false;
}

static void input(const sapp_event* ev) {
    simgui_handle_event(ev);
}

static void cleanup(void) {
    sfdlg_shutdown();
    simgui_shutdown();
    sg_shutdown();
}

sapp_desc sokol_main(int argc, char* argv[]) {
    (void)argc; (void)argv;
    return (sapp_desc){
        .init_cb = init,
        .frame_cb = frame,
        .event_cb = input,
        .cleanup_cb = cleanup,
        .width = 800,
        .height = 600,
        .depth_format = SAPP_PIXELFORMAT_NONE,
        .window_title = "filedialog-sapp.c",
        .icon.sokol_default = true,
        .logger.func = slog_func,
    };
}
