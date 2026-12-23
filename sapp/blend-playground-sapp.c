//------------------------------------------------------------------------------
//  blend-playground-sapp.c
//
//  Test/demonstrate blend state configuration.
//------------------------------------------------------------------------------
#include "sokol_app.h"
#include "sokol_gfx.h"
#include "sokol_log.h"
#include "sokol_fetch.h"
#include "sokol_glue.h"
#define VECMATH_GENERICS
#include "vecmath/vecmath.h"
#include "cimgui.h"
#define SOKOL_IMGUI_IMPL
#include "sokol_imgui.h"
#define SOKOL_GFX_IMGUI_IMPL
#include "sokol_gfx_imgui.h"
#define SOKOL_APP_IMGUI_IMPL
#include "sokol_app_imgui.h"
#include "util/fileutil.h"
#include "qoi/qoi.h"
#include "blend-playground-sapp.glsl.h"

#define MAX_FILE_SIZE (768 * 1024)
#define NUM_BLEND_FACTORS (19)
#define NUM_BLEND_OPS (5)
#define MAX_SCALE (4.0f)
#define MIN_SCALE (0.25f)

static const char* blend_factor_names[NUM_BLEND_FACTORS] = {
    "Zero",
    "One",
    "SrcColor",
    "OneMinusSrcColor",
    "SrcAlpha",
    "OneMinusSrcAlpha",
    "DstColor",
    "OneMinusDstColor",
    "DstAlpha",
    "OneMinusDstAlpha",
    "SrcAlphaSaturated",
    "BlendColor",
    "OneMinusBlendColor",
    "BlendAlpha",
    "OneMinusBlendAlpha",
    "Src1Color",
    "OneMinusSrc1Color",
    "Src1Alpha",
    "OneMinusSrc1Alpha",
};

static const sg_blend_factor blend_factors[NUM_BLEND_FACTORS] = {
    SG_BLENDFACTOR_ZERO,
    SG_BLENDFACTOR_ONE,
    SG_BLENDFACTOR_SRC_COLOR,
    SG_BLENDFACTOR_ONE_MINUS_SRC_COLOR,
    SG_BLENDFACTOR_SRC_ALPHA,
    SG_BLENDFACTOR_ONE_MINUS_SRC_ALPHA,
    SG_BLENDFACTOR_DST_COLOR,
    SG_BLENDFACTOR_ONE_MINUS_DST_COLOR,
    SG_BLENDFACTOR_DST_ALPHA,
    SG_BLENDFACTOR_ONE_MINUS_DST_ALPHA,
    SG_BLENDFACTOR_SRC_ALPHA_SATURATED,
    SG_BLENDFACTOR_BLEND_COLOR,
    SG_BLENDFACTOR_ONE_MINUS_BLEND_COLOR,
    SG_BLENDFACTOR_BLEND_ALPHA,
    SG_BLENDFACTOR_ONE_MINUS_BLEND_ALPHA,
    SG_BLENDFACTOR_SRC1_COLOR,
    SG_BLENDFACTOR_ONE_MINUS_SRC1_COLOR,
    SG_BLENDFACTOR_SRC1_ALPHA,
    SG_BLENDFACTOR_ONE_MINUS_SRC1_ALPHA,
};

static const char* blend_op_names[NUM_BLEND_OPS] = {
    "Add",
    "Subtract",
    "ReverseSubtract",
    "Min",
    "Max",
};

static const sg_blend_op blend_ops[NUM_BLEND_OPS] = {
    SG_BLENDOP_ADD,
    SG_BLENDOP_SUBTRACT,
    SG_BLENDOP_REVERSE_SUBTRACT,
    SG_BLENDOP_MIN,
    SG_BLENDOP_MAX,
};

enum {
    SHADER_STD = 0,
    SHADER_DUALSRC = 1,
    NUM_SHADERS,
};

static struct {
    sg_pipeline bg_pip;
    sg_blend_state blend;
    sg_color blend_color;
    sg_color src1_color;
    struct {
        bool valid;
        sg_image img;
        sg_view tex_view;
        sg_sampler smp;
        sg_pipeline pip;
        sg_shader shaders[NUM_SHADERS];
        float width;
        float height;
    } image;
    struct {
        sg_image img;
        sg_view att_view;
        sg_view tex_view;
        sg_sampler smp;
        sg_pipeline pip;
    } compose;
    struct {
        float scale;
        vec2_t offset;
    } ctrl;
    struct {
        float alpha_scale;
        bool premultiplied_alpha;
        int src_factor_rgb_sel;
        int dst_factor_rgb_sel;
        int op_rgb_sel;
        int src_factor_alpha_sel;
        int dst_factor_alpha_sel;
        int op_alpha_sel;
        const char* msg;
    } ui;
    struct {
        sfetch_error_t error;
        bool qoi_decode_failed;
        uint8_t buf[MAX_FILE_SIZE];
    } file;
} state;

static bool draw_ui(void);
static void fetch_callback(const sfetch_response_t* response);
static void recreate_pipeline(void);
static void recreate_compose_image_and_views(void);
static img_vs_params_t image_vs_params(void);
static img_fs_params_t image_fs_params(void);
static void validate_rgb(void);
static void validate_alpha(void);
static void set_src_factor_rgb(sg_blend_factor f);
static void set_dst_factor_rgb(sg_blend_factor f);
static void set_op_rgb(sg_blend_op op);
static void set_src_factor_alpha(sg_blend_factor f);
static void set_dst_factor_alpha(sg_blend_factor f);
static void set_op_alpha(sg_blend_op op);
static void ctrl_reset(void);
static void ctrl_move(float dx, float dy);
static void ctrl_scale(float d);
static bool is_dualsrc_blend_factor(sg_blend_factor f);
static bool is_dualsrc_blend(void);

static void init(void) {
    sg_setup(&(sg_desc){
        .environment = sglue_environment(),
        .logger.func = slog_func,
    });
    sgimgui_setup(&(sgimgui_desc_t){0});
    sappimgui_setup();
    simgui_setup(&(simgui_desc_t){
        .logger.func = slog_func,
    });
    sfetch_setup(&(sfetch_desc_t){
        .max_requests = 1,
        .num_channels = 1,
        .num_lanes = 1,
        .android.asset_manager = sapp_android_get_asset_manager(),
        .logger.func = slog_func,
    });

    // initial UI state
    ctrl_reset();
    state.blend.enabled = true;
    state.blend_color = (sg_color){ 1.0f, 1.0f, 1.0f, 1.0f };
    state.src1_color = (sg_color){ 1.0f, 1.0f, 1.0f, 1.0f };
    state.ui.alpha_scale = 1.0f;
    set_src_factor_rgb(SG_BLENDFACTOR_SRC_ALPHA);
    set_dst_factor_rgb(SG_BLENDFACTOR_ONE_MINUS_SRC_ALPHA);
    set_op_rgb(SG_BLENDOP_ADD);
    set_src_factor_alpha(SG_BLENDFACTOR_ZERO);
    set_dst_factor_alpha(SG_BLENDFACTOR_ONE);
    set_op_alpha(SG_BLENDOP_ADD);

    // create pipeline and shader to draw a bufferless fullscreen triangle as background
    state.bg_pip = sg_make_pipeline(&(sg_pipeline_desc){
        .shader = sg_make_shader(bg_shader_desc(sg_query_backend())),
        .depth = {
            .write_enabled = false,
            .pixel_format = SG_PIXELFORMAT_NONE,
        },
        .colors[0].pixel_format = SG_PIXELFORMAT_RGBA8,
        .label = "background-pipeline"
    });

    // create sampler and pipeline for the alpha-test image
    state.image.shaders[SHADER_STD] = sg_make_shader(img_std_shader_desc(sg_query_backend()));
    if (sg_query_features().dual_source_blending) {
        state.image.shaders[SHADER_DUALSRC] = sg_make_shader(img_dualsrc_shader_desc(sg_query_backend()));
    }
    state.image.smp = sg_make_sampler(&(sg_sampler_desc){
        .min_filter = SG_FILTER_LINEAR,
        .mag_filter = SG_FILTER_LINEAR,
        .wrap_u = SG_WRAP_CLAMP_TO_EDGE,
        .wrap_v = SG_WRAP_CLAMP_TO_EDGE,
        .label = "img-sampler",
    });
    recreate_pipeline();

    // create resources for rendering offscreen render target into canvas
    recreate_compose_image_and_views();
    state.compose.smp = sg_make_sampler(&(sg_sampler_desc){
        .min_filter = SG_FILTER_NEAREST,
        .mag_filter = SG_FILTER_NEAREST,
        .wrap_u = SG_WRAP_CLAMP_TO_EDGE,
        .wrap_v = SG_WRAP_CLAMP_TO_EDGE,
        .label = "offscreen-sampler",
    });
    state.compose.pip = sg_make_pipeline(&(sg_pipeline_desc){
        .shader = sg_make_shader(compose_shader_desc(sg_query_backend())),
        .primitive_type = SG_PRIMITIVETYPE_TRIANGLE_STRIP,
        .color_count = 1,
        .colors[0].blend = {
            .enabled = true,
            .src_factor_rgb = SG_BLENDFACTOR_SRC_ALPHA,
            .dst_factor_rgb = SG_BLENDFACTOR_ONE_MINUS_SRC_ALPHA,
            .src_factor_alpha = SG_BLENDFACTOR_ZERO,
            .dst_factor_alpha = SG_BLENDFACTOR_ONE,
        },
        .label = "offscreen-pipeline",
    });

    // start loading example texture
    char path_buf[512];
    state.file.error = SFETCH_ERROR_NO_ERROR;
    sfetch_send(&(sfetch_request_t){
        .path = fileutil_get_path("dice.qoi", path_buf, sizeof(path_buf)),
        .callback = fetch_callback,
        .buffer = SFETCH_RANGE(state.file.buf),
    });
}

static void frame(void) {
    sfetch_dowork();
    bool pip_dirty = draw_ui();
    if (pip_dirty) {
        recreate_pipeline();
    }

    // offscreen pass to render blended test-image
    sg_begin_pass(&(sg_pass){
        .action.colors[0] = { .load_action = SG_LOADACTION_DONTCARE },
        .attachments.colors[0] = state.compose.att_view,
    });

    // draw background
    const bg_params_t bg_params = { .light = 0.6f, .dark = 0.4f };
    sg_apply_pipeline(state.bg_pip);
    sg_apply_uniforms(UB_bg_params, &SG_RANGE(bg_params));
    sg_draw(0, 3, 1);

    // draw image
    if (state.image.valid) {
        const img_vs_params_t img_vs_params = image_vs_params();
        const img_fs_params_t img_fs_params = image_fs_params();
        sg_apply_pipeline(state.image.pip);
        sg_apply_bindings(&(sg_bindings){
            .views[VIEW_tex] = state.image.tex_view,
            .samplers[SMP_smp] = state.image.smp,
        });
        sg_apply_blend_color(state.blend_color);
        sg_apply_uniforms(UB_img_vs_params, &SG_RANGE(img_vs_params));
        sg_apply_uniforms(UB_img_fs_params, &SG_RANGE(img_fs_params));
        sg_draw(0, 4, 1);
    }
    sg_end_pass();

    // display-pass to compose the offscreen image with a test-color-cleared canvas
    simgui_flush();
    sg_begin_pass(&(sg_pass){
        .action.colors[0] = {
            .load_action = SG_LOADACTION_CLEAR, .clear_value = { 1.0f, 0.0f, 1.0f, 1.0f }
        },
        .swapchain = sglue_swapchain(),
    });
    sg_apply_pipeline(state.compose.pip);
    sg_apply_bindings(&(sg_bindings){
        .views[VIEW_tex] = state.compose.tex_view,
        .samplers[SMP_smp] = state.compose.smp,
    });
    sg_draw(0, 3, 1);
    simgui_draw();
    sg_end_pass();
    sg_commit();
}

static void cleanup(void) {
    sfetch_shutdown();
    sappimgui_shutdown();
    simgui_shutdown();
    sgimgui_shutdown();
    sg_shutdown();
}

static void input(const sapp_event* ev) {
    sappimgui_track_event(ev);
    if (simgui_handle_event(ev)) {
        return;
    } else switch (ev->type) {
        case SAPP_EVENTTYPE_RESIZED:
            recreate_compose_image_and_views();
            break;
        case SAPP_EVENTTYPE_KEY_DOWN:
            if (ev->key_code == SAPP_KEYCODE_SPACE) {
                ctrl_reset();
            }
            break;
        case SAPP_EVENTTYPE_MOUSE_MOVE:
            if (ev->modifiers & SAPP_MODIFIER_LMB) {
                ctrl_move(ev->mouse_dx, ev->mouse_dy);
            }
            break;
        case SAPP_EVENTTYPE_MOUSE_SCROLL:
            ctrl_scale(ev->scroll_y * 0.25f);
            break;
        default:
            break;
    }
}

static bool draw_ui(void) {
    bool pip_dirty = false;
    sappimgui_track_frame();
    simgui_new_frame(&(simgui_frame_desc_t){
        .width = sapp_width(),
        .height = sapp_height(),
        .delta_time = sapp_frame_duration(),
        .dpi_scale = sapp_dpi_scale(),
    });
    if (igBeginMainMenuBar()) {
        sgimgui_draw_menu("sokol-gfx");
        sappimgui_draw_menu("sokol-app");
        igEndMainMenuBar();
    }
    sgimgui_draw();
    sappimgui_draw();
    igSetNextWindowPos((ImVec2){ 20, 30 }, ImGuiCond_Once);
    if (igBegin("Controls", 0, ImGuiWindowFlags_AlwaysAutoResize)) {
        if (state.file.error != SFETCH_ERROR_NO_ERROR) {
            igText("Failed to load image.");
        } else if (!state.image.valid) {
            igText("Loading image...");
        } else {
            igSeparatorText("Camera");
            igSliderFloat("Zoom", &state.ctrl.scale, MIN_SCALE, MAX_SCALE);
            igSliderFloat2("Pan", (float*)&state.ctrl.offset, -sapp_widthf() * 0.5f, sapp_width() * 0.5f);
            if (igButton("Reset")) {
                state.ctrl.scale = 1.0f;
                state.ctrl.offset = vec2(0.0f, 0.0f);
            }
            igSeparatorText("Texture Properties");
            igSliderFloat("Alpha Scale", &state.ui.alpha_scale, 0.0f, 1.0f);
            igCheckbox("Premultiplied Alpha", &state.ui.premultiplied_alpha);
            igSeparatorText("RGB Blend State");
            if (igComboChar("Src Factor##RGB", &state.ui.src_factor_rgb_sel, blend_factor_names, NUM_BLEND_FACTORS)) {
                set_src_factor_rgb(blend_factors[state.ui.src_factor_rgb_sel]);
                validate_rgb();
                pip_dirty = true;
            }
            if (igComboChar("Blend Op##RGB", &state.ui.op_rgb_sel, blend_op_names, NUM_BLEND_OPS)) {
                set_op_rgb(blend_ops[state.ui.op_rgb_sel]);
                validate_rgb();
                pip_dirty = true;
            }
            if (igComboChar("Dst Factor##RGB", &state.ui.dst_factor_rgb_sel, blend_factor_names, NUM_BLEND_FACTORS)) {
                set_dst_factor_rgb(blend_factors[state.ui.dst_factor_rgb_sel]);
                validate_rgb();
                pip_dirty = true;
            }
            igSeparatorText("Alpha Blend State");
            if (igComboChar("Src Factor##Alpha", &state.ui.src_factor_alpha_sel, blend_factor_names, NUM_BLEND_FACTORS)) {
                set_src_factor_alpha(blend_factors[state.ui.src_factor_alpha_sel]);
                validate_alpha();
                pip_dirty = true;
            }
            if (igComboChar("Blend Op##Alpha", &state.ui.op_alpha_sel, blend_op_names, NUM_BLEND_OPS)) {
                set_op_alpha(blend_ops[state.ui.op_alpha_sel]);
                validate_alpha();
                pip_dirty = true;
            }
            if (igComboChar("Dst Factor##Alpha", &state.ui.dst_factor_alpha_sel, blend_factor_names, NUM_BLEND_FACTORS)) {
                set_dst_factor_alpha(blend_factors[state.ui.dst_factor_alpha_sel]);
                validate_alpha();
                pip_dirty = true;
            }
            igSeparatorText("Input Colors");
            igColorEdit4("Blend Color", (float*)&state.blend_color, ImGuiColorEditFlags_AlphaBar);
            igColorEdit4("Src1 Color", (float*)&state.src1_color, ImGuiColorEditFlags_AlphaBar);
            igSeparatorText("Validation");
            if (0 == state.ui.msg) {
                igText("All ok.");
            } else {
                igText("%s", state.ui.msg);
            }
        }
    }
    igEnd();
    return pip_dirty;
}

static void recreate_pipeline(void) {
    if (state.image.pip.id != SG_INVALID_ID) {
        sg_destroy_pipeline(state.image.pip);
        state.image.pip.id = SG_INVALID_ID;
    }

    const int shd_index = (sg_query_features().dual_source_blending && is_dualsrc_blend()) ? SHADER_DUALSRC : SHADER_STD;

    // synthesize vertices in vertex shader
    state.image.pip = sg_make_pipeline(&(sg_pipeline_desc){
        .shader = state.image.shaders[shd_index],
        .primitive_type = SG_PRIMITIVETYPE_TRIANGLE_STRIP,
        .depth = {
            .pixel_format = SG_PIXELFORMAT_NONE,
            .write_enabled = false,
        },
        .color_count = 1,
        .colors[0] = {
            .pixel_format = SG_PIXELFORMAT_RGBA8,
            .blend = state.blend,
        },
        .blend_color = state.blend_color,
        .label = "img-pipeline",
    });

}

static void recreate_compose_image_and_views(void) {
    if (state.compose.img.id != SG_INVALID_ID) {
        sg_destroy_image(state.compose.img);
        state.compose.img.id = SG_INVALID_ID;
    }
    if (state.compose.att_view.id != SG_INVALID_ID) {
        sg_destroy_view(state.compose.att_view);
        state.compose.att_view.id = SG_INVALID_ID;
    }
    if (state.compose.tex_view.id != SG_INVALID_ID) {
        sg_destroy_view(state.compose.tex_view);
        state.compose.tex_view.id = SG_INVALID_ID;
    }
    state.compose.img = sg_make_image(&(sg_image_desc){
        .usage = { .color_attachment = true },
        .width = sapp_width(),
        .height = sapp_height(),
        .pixel_format = SG_PIXELFORMAT_RGBA8,
        .label = "compose-image",
    });
    state.compose.att_view = sg_make_view(&(sg_view_desc){
        .color_attachment = { .image = state.compose.img },
        .label = "compose-color-attachment",
    });
    state.compose.tex_view = sg_make_view(&(sg_view_desc){
        .texture = { .image = state.compose.img },
        .label = "compose-tex-view",
    });
}

static void create_image(const void* qoi_data_ptr, size_t qoi_data_size) {
    if (state.image.img.id != SG_INVALID_ID) {
        sg_destroy_image(state.image.img);
        state.image.img.id = SG_INVALID_ID;
    }
    if (state.image.tex_view.id != SG_INVALID_ID) {
        sg_destroy_view(state.image.tex_view);
        state.image.tex_view.id = SG_INVALID_ID;
    }
    state.image.valid = false;
    qoi_desc qoi;
    void* pixels = qoi_decode(qoi_data_ptr, (int)qoi_data_size, &qoi, 4);
    if (!pixels) {
        state.file.qoi_decode_failed = true;
        return;
    }
    state.image.width = (float)qoi.width;
    state.image.height = (float)qoi.height;
    state.image.img = sg_make_image(&(sg_image_desc){
        .pixel_format = SG_PIXELFORMAT_RGBA8,
        .width = (int)qoi.width,
        .height = (int)qoi.height,
        .data = {
            .ptr = pixels,
            .size = qoi.width * qoi.height * 4,
        },
        .label = "qoi-image",
    });
    free(pixels);
    state.image.tex_view = sg_make_view(&(sg_view_desc){
        .texture = { .image = state.image.img },
        .label = "qoi-image-texview",
    });
    state.image.valid = true;
}

static img_vs_params_t image_vs_params(void) {
    return (img_vs_params_t){
        .offset = {
            .x = state.ctrl.offset.x / (0.5f * sapp_widthf()),
            .y = -state.ctrl.offset.y / (0.5f * sapp_heightf()),
        },
        .scale = {
            .x = (state.image.width / sapp_widthf()) * state.ctrl.scale,
            .y = (state.image.height / sapp_heightf()) * state.ctrl.scale,
        },
    };
}

static img_fs_params_t image_fs_params(void) {
    return (img_fs_params_t){
        .alpha_scale = state.ui.alpha_scale,
        .premultiplied_alpha = state.ui.premultiplied_alpha ? 1 : 0,
        .src1_color = {
            .x = state.src1_color.r,
            .y = state.src1_color.g,
            .z = state.src1_color.b,
            .w = state.src1_color.a,
        },
    };
}

static void fetch_callback(const sfetch_response_t* response) {
    if (response->fetched) {
        state.file.error = SFETCH_ERROR_NO_ERROR;
        create_image(response->data.ptr, response->data.size);
    } else if (response->failed) {
        state.file.error = response->error_code;
    }
}

static void ctrl_reset(void) {
    state.ctrl.scale = 0.75;
    state.ctrl.offset.x = 0.0f;
    state.ctrl.offset.y = 0.0f;
}

static void ctrl_move(float dx, float dy) {
    state.ctrl.offset.x += dx;
    state.ctrl.offset.y += dy;
}

static void ctrl_scale(float ds) {
    state.ctrl.scale *= expf(ds);
    if (state.ctrl.scale > MAX_SCALE) {
        state.ctrl.scale = MAX_SCALE;
    } else if (state.ctrl.scale < MIN_SCALE) {
        state.ctrl.scale = MIN_SCALE;
    }
}

static bool is_dualsrc_blend_factor(sg_blend_factor f) {
    return (f == SG_BLENDFACTOR_SRC1_ALPHA)
        || (f == SG_BLENDFACTOR_SRC1_COLOR)
        || (f == SG_BLENDFACTOR_ONE_MINUS_SRC1_ALPHA)
        || (f == SG_BLENDFACTOR_ONE_MINUS_SRC1_COLOR);
}

static bool is_dualsrc_blend(void) {
    return is_dualsrc_blend_factor(state.blend.src_factor_rgb)
        || is_dualsrc_blend_factor(state.blend.dst_factor_rgb)
        || is_dualsrc_blend_factor(state.blend.src_factor_alpha)
        || is_dualsrc_blend_factor(state.blend.dst_factor_alpha);
}

static bool is_blend_color(sg_blend_factor f) {
    return (f == SG_BLENDFACTOR_BLEND_COLOR) || (f == SG_BLENDFACTOR_ONE_MINUS_BLEND_COLOR);
}

static bool is_blend_alpha(sg_blend_factor f) {
    return (f == SG_BLENDFACTOR_BLEND_ALPHA) || (f == SG_BLENDFACTOR_ONE_MINUS_BLEND_ALPHA);
}

static int find_blend_factor_index(sg_blend_factor f) {
    for (int i = 0; i < NUM_BLEND_FACTORS; i++) {
        if (f == blend_factors[i]) {
            return i;
        }
    }
    return 0;
}

static int find_blend_op_index(sg_blend_op op) {
    for (int i = 0; i < NUM_BLEND_OPS; i++) {
        if (op == blend_ops[i]) {
            return i;
        }
    }
    return 0;
}

static void validate_rgb(void) {
    state.ui.msg = 0;
    const sg_blend_factor src_rgb = state.blend.src_factor_rgb;
    const sg_blend_factor dst_rgb = state.blend.dst_factor_rgb;
    const sg_blend_op op_rgb = state.blend.op_rgb;
    if ((op_rgb == SG_BLENDOP_MIN) || (op_rgb == SG_BLENDOP_MAX)) {
        if ((src_rgb != SG_BLENDFACTOR_ONE) || (dst_rgb != SG_BLENDFACTOR_ONE)) {
            set_src_factor_rgb(SG_BLENDFACTOR_ONE);
            set_dst_factor_rgb(SG_BLENDFACTOR_ONE);
            state.ui.msg = "Blend op min/max requires src/dst factor one/one";
        }
    }
    if (is_dualsrc_blend() && !sg_query_features().dual_source_blending) {
        set_src_factor_rgb(SG_BLENDFACTOR_SRC_ALPHA);
        set_dst_factor_rgb(SG_BLENDFACTOR_ONE_MINUS_SRC_ALPHA);
        set_op_rgb(SG_BLENDOP_ADD);
        state.ui.msg = "Dual source blending not supported";
    }
    // this exception actually only affects WebGL2
    if (sg_query_backend() == SG_BACKEND_GLES3) {
        if ((is_blend_color(src_rgb) && is_blend_alpha(dst_rgb)) ||
            (is_blend_alpha(src_rgb) && is_blend_color(dst_rgb)))
        {
            set_src_factor_rgb(SG_BLENDFACTOR_SRC_ALPHA);
            set_dst_factor_rgb(SG_BLENDFACTOR_ONE_MINUS_SRC_ALPHA);
            set_op_rgb(SG_BLENDOP_ADD);
            state.ui.msg = "Invalid blend combo on WebGL2";
        }
    }
}

static void validate_alpha(void) {
    state.ui.msg = 0;
    const sg_blend_factor src_a = state.blend.src_factor_alpha;
    const sg_blend_factor dst_a = state.blend.dst_factor_alpha;
    const sg_blend_op op_a = state.blend.op_alpha;
    if ((op_a == SG_BLENDOP_MIN) || (op_a == SG_BLENDOP_MAX)) {
        if ((src_a != SG_BLENDFACTOR_ONE) || (dst_a != SG_BLENDFACTOR_ONE)) {
            set_src_factor_alpha(SG_BLENDFACTOR_ONE);
            set_dst_factor_alpha(SG_BLENDFACTOR_ONE);
            state.ui.msg = "Blend op min/max requires src/dst factor one/one";
        }
    } else if (is_dualsrc_blend() && !sg_query_features().dual_source_blending) {
        set_src_factor_alpha(SG_BLENDFACTOR_ZERO);
        set_dst_factor_alpha(SG_BLENDFACTOR_ONE);
        state.ui.msg = "Dual source blending not supported";
    }
}

static void set_src_factor_rgb(sg_blend_factor f) {
    state.blend.src_factor_rgb = f;
    state.ui.src_factor_rgb_sel = find_blend_factor_index(f);
}

static void set_dst_factor_rgb(sg_blend_factor f) {
    state.blend.dst_factor_rgb = f;
    state.ui.dst_factor_rgb_sel = find_blend_factor_index(f);
}

static void set_op_rgb(sg_blend_op op) {
    state.blend.op_rgb = op;
    state.ui.op_rgb_sel = find_blend_op_index(op);
}

static void set_src_factor_alpha(sg_blend_factor f) {
    state.blend.src_factor_alpha = f;
    state.ui.src_factor_alpha_sel = find_blend_factor_index(f);
}

static void set_dst_factor_alpha(sg_blend_factor f) {
    state.blend.dst_factor_alpha = f;
    state.ui.dst_factor_alpha_sel = find_blend_factor_index(f);
}

static void set_op_alpha(sg_blend_op op) {
    state.blend.op_alpha = op;
    state.ui.op_alpha_sel = find_blend_op_index(op);
}

sapp_desc sokol_main(int argc, char* argv[]) {
    (void)argc; (void)argv;
    return (sapp_desc){
        .init_cb = init,
        .frame_cb = frame,
        .cleanup_cb = cleanup,
        .event_cb = input,
        .width = 800,
        .height = 600,
        .sample_count = 1,
        .depth_format = SAPP_PIXELFORMAT_NONE,
        .window_title = "blend-playground-sapp.c",
        .icon.sokol_default = true,
        .logger.func = slog_func,
    };
}
