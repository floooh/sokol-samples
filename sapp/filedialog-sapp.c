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
    struct {
        char status_msg[256];
        uint32_t status_counter;
    } ui;
    char text_buffer[MAX_TEXT_SIZE];
} state;

static void ui_save(bool quick_save);
static void ui_load(void);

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

    // a simple Dear ImGui window with Save As..., Save... and Load...
    // buttons, and a text input field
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
        // ...and a text input field...
        const ImGuiInputTextFlags text_flags = ImGuiInputTextFlags_None;
        igInputTextMultilineEx("##text", state.text_buffer, sizeof(state.text_buffer),
            (ImVec2){-FLT_MIN, -igGetTextLineHeightWithSpacing() }, text_flags, 0, 0);
        if (state.ui.status_counter > 0) {
            igPushStyleColor(ImGuiCol_Text, 0xFF00FFFF);
            igText("%d: %s", (int)state.ui.status_counter, state.ui.status_msg);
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
    vsnprintf(state.ui.status_msg, sizeof(state.ui.status_msg), fmt, args);
    va_end(args);
    state.ui.status_counter += 1;
}

static const char* err_to_str(sfdlg_error_t err) {
    switch (err) {
        case SFDLG_ERROR_NONE: return "no error"; break;
        case SFDLG_ERROR_CANCELLED: return "dialog was cancelled"; break;
        case SFDLG_ERROR_NOT_SUPPORTED: return "no file dialog support on this platform"; break;
        case SFDLG_ERROR_NO_USER_ACTIVATION: return "[web] not called inside activation period"; break;
        case SFDLG_ERROR_DIALOG_FAILED: return "general failure (see log output)"; break;
        case SFDLG_ERROR_PATH_TOO_LONG: return "filesystem path too long (> SFDLG_MAX_PATH_LENGTH)"; break;
        case SFDLG_ERROR_FILE_NOT_FOUND: return "the selected file does not exist"; break;
        case SFDLG_ERROR_READ_FAILED: return "could not read file (no access, not a regular file, read error, ...)"; break;
        case SFDLG_ERROR_WRITE_FAILED: return "could not create or write file"; break;
        case SFDLG_ERROR_FILE_TOO_BIG: return "file too big (> size_t or .max_file)"; break;
        default: return "FIXME: unknown sfdlg_error_t value";
    }
}

// the save callback is only useful to check for errors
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
}

// kick off the save action, quick_save=true saves to the
// last selected path
// NOTE: Firefox and Safari don't have a file dialog for
// save actions, instead this will simply do a 'download'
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
    });
    if (!res) {
        ui_log("[error] sokol-filedialog still busy");
    }
}

static void ui_load(void) {
    bool res = sfdlg_load(&(sfdlg_load_desc_t){
        .parent_window = sapp_get_platform_window(),
        .title = "Load Text...",
        .max_size = sizeof(state.text_buffer) - 1,
        .callback = load_cb,
    });
    if (!res) {
        ui_log("[error] sokol-filedialog still busy");
    }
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
