//------------------------------------------------------------------------------
//  stencilref-sapp.c
//
//  Test/demonstrate stencil buffer features and sg_apply_stencil_ref().
//------------------------------------------------------------------------------
#include "sokol_app.h"
#include "sokol_gfx.h"
#include "sokol_log.h"
#include "sokol_glue.h"
#define SOKOL_SHAPE_IMPL
#include "sokol_shape.h"
#define SOKOL_DEBUGTEXT_IMPL
#include "sokol_debugtext.h"
#define VECMATH_GENERICS
#include "vecmath/vecmath.h"
#include "util/camera.h"
#include "dbgui/dbgui.h"
#include "stencilref-sapp.glsl.h"
#include <assert.h>

#define NUM_FACES (6)
#define EDGE_SIZE (0.06f)

static struct {
    sg_pass_action pass_action;
    struct {
        sg_pipeline mask;
        // [0]: stencil test off, [1]: stencil test on
        sg_pipeline walls[2];
        sg_pipeline shapes[2];
        sg_pipeline frame;
    } pip;
    sg_bindings bind;
    sshape_element_range_t cube;
    sshape_element_range_t edges;
    sshape_element_range_t shapes[NUM_FACES];
    camera_t cam;
    float shape_rot;
    bool stencil_off;
    bool paused;
} state;

static const vec4_t wall_colors[NUM_FACES] = {
    { 0.90f, 0.35f, 0.30f, 1.0f },
    { 0.30f, 0.70f, 0.40f, 1.0f },
    { 0.30f, 0.50f, 0.90f, 1.0f },
    { 0.90f, 0.70f, 0.25f, 1.0f },
    { 0.65f, 0.40f, 0.85f, 1.0f },
    { 0.25f, 0.75f, 0.80f, 1.0f },
};

static void build_shapes_and_pips(void);
static mat44_t shape_transform(void);

static void init(void) {
    sg_setup(&(sg_desc){
        .environment = sglue_environment(),
        .logger.func = slog_func,
    });
    _dbgui_setup();
    sdtx_setup(&(sdtx_desc_t){
        .fonts[0] = sdtx_font_oric(),
        .logger.func = slog_func,
    });
    cam_init(&state.cam, &(camera_desc_t){
        .min_dist = 1.5f,
        .max_dist = 8.0f,
        .distance = 2.6f,
        .latitude = 25.0f,
        .longitude = 35.0f,
        .fov = 45.0f,
        .nearz = 0.1f,
        .farz = 10.0f,
    });
    state.pass_action = (sg_pass_action){
        .colors[0] = {
            .load_action = SG_LOADACTION_CLEAR,
            .clear_value = { 0.08f, 0.08f, 0.10f, 1.0f }
        },
        .stencil = {
            .load_action = SG_LOADACTION_CLEAR,
            .clear_value = 0,
        }
    };
    build_shapes_and_pips();
}

static uint8_t face_ref(int i) {
    return (uint8_t)i + 1;
}

static void draw(sshape_element_range_t range, mat44_t model, mat44_t view_proj, vec4_t color, bool is_wall) {
    const vs_params_t vs_params = { .mvp = vm_mul(model, view_proj), .model = model };
    const fs_params_t fs_params = { .color = color, .is_wall = is_wall ? 1.0f : 0.0f };
    sg_apply_uniforms(UB_vs_params, &SG_RANGE(vs_params));
    sg_apply_uniforms(UB_fs_params, &SG_RANGE(fs_params));
    sg_draw(range.base_element, range.num_elements, 1);
}

static void frame(void) {
    const float dt = (float)sapp_frame_duration();
    if (!state.paused) {
        state.shape_rot += 60.0f * dt;
        if (!cam_orbiting(&state.cam)) {
            cam_orbit(&state.cam, 25.0f * dt, 0.0f);
        }
    }
    cam_update(&state.cam, sapp_width(), sapp_height());

    // help text
    sdtx_canvas(sapp_widthf() * 0.5f, sapp_heightf() * 0.5f);
    sdtx_origin(1.0f, 2.0f);
    sdtx_printf("1: stencil test %s\n", state.stencil_off ? "OFF" : "ON");
    sdtx_puts("SPACE: pause\nmouse/touch: orbit, zoom");

    const mat44_t view_proj = state.cam.view_proj;
    const mat44_t cube_tform = mat44_identity();
    const mat44_t shape_tform = shape_transform();
    const int stencil = state.stencil_off ? 0 : 1;

    // draw everything in a single render pass
    _dbgui_update();
    sg_begin_pass(&(sg_pass){ .action = state.pass_action, .swapchain = sglue_swapchain() });
    // 1. one stencil ref per cube face
    sg_apply_pipeline(state.pip.mask);
    sg_apply_bindings(&state.bind);
    for (int i = 0; i < NUM_FACES; i++) {
        sshape_element_range_t face = state.cube;
        face.base_element += i * 6;
        face.num_elements = 6;
        sg_apply_stencil_ref(face_ref(i));
        draw(face, cube_tform, view_proj, wall_colors[i], false);
    }
    // 2. the 'rooms'
    sg_apply_pipeline(state.pip.walls[stencil]);
    sg_apply_bindings(&state.bind);
    for (int i = 0; i < NUM_FACES; i++) {
        sg_apply_stencil_ref(face_ref(i));
        draw(state.cube, cube_tform, view_proj, wall_colors[i], true);
    }
    sg_apply_pipeline(state.pip.shapes[stencil]);
    sg_apply_bindings(&state.bind);
    for (int i = 0; i < NUM_FACES; i++) {
        sg_apply_stencil_ref(face_ref(i));
        draw(state.shapes[i], shape_tform, view_proj, wall_colors[(i + 3) % NUM_FACES], false);
    }
    // 3. the cube edges
    sg_apply_pipeline(state.pip.frame);
    sg_apply_bindings(&state.bind);
    draw(state.edges, cube_tform, view_proj, vec4(0.9f, 0.9f, 0.9f, 1.0f), false);

    sdtx_draw();
    _dbgui_draw();
    sg_end_pass();
    sg_commit();
}

static void input(const sapp_event* ev) {
    if (_dbgui_event_with_retval(ev)) {
        return;
    }
    if (ev->type == SAPP_EVENTTYPE_KEY_DOWN) {
        switch (ev->key_code) {
            case SAPP_KEYCODE_1: state.stencil_off = !state.stencil_off; break;
            case SAPP_KEYCODE_SPACE: state.paused = !state.paused; break;
            default: break;
        }
    }
    cam_handle_event(&state.cam, ev);
}

static void cleanup(void) {
    sdtx_shutdown();
    _dbgui_shutdown();
    sg_shutdown();
}

static mat44_t shape_transform(void) {
    const mat44_t rx = mat44_rotation_x(vm_radians(state.shape_rot * 0.7f));
    const mat44_t ry = mat44_rotation_y(vm_radians(state.shape_rot));
    return vm_mul(rx, ry);
}

static sshape_mat4_t translate(float tx, float ty, float tz) {
    mat44_t m = mat44_translation(tx, ty, tz);
    return sshape_mat4((const float*)&m);
}

static void build_edges(sshape_state_t* shp) {
    const float l = 1.0f + EDGE_SIZE;
    for (int i = 0; i < 12; i++) {
        const int axis = i / 4;
        const float a = (i & 1) ? 0.5f : -0.5f;
        const float b = (i & 2) ? 0.5f : -0.5f;
        sshape_mat4_t t;
        switch (axis) {
            case 0:  t = translate(0, a, b); break;
            case 1:  t = translate(a, 0, b); break;
            default: t = translate(a, b, 0); break;
        }
        sshape_build_box(shp, &(sshape_box_t){
            .width  = (axis == 0) ? l : EDGE_SIZE,
            .height = (axis == 1) ? l : EDGE_SIZE,
            .depth  = (axis == 2) ? l : EDGE_SIZE,
            .merge  = i > 0,
            .transform = t,
        });
    }
}

static void build_shapes_and_pips(void) {
    static uint8_t vertices[256 * 1024];
    static uint16_t indices[32 * 1024];
    sshape_state_t shp = {
        .vertices.buffer = SSHAPE_RANGE(vertices),
        .indices.buffer = SSHAPE_RANGE(indices),
    };

    // cube faces
    sshape_build_box(&shp, &(sshape_box_t){0});
    state.cube = sshape_element_range(&shp);

    // cube edges
    build_edges(&shp);
    state.edges = sshape_element_range(&shp);

    // shapes inside the cube
    sshape_build_torus(&shp, &(sshape_torus_t){ .radius = 0.32f, .ring_radius = 0.13f, .sides = 24, .rings = 48 });
    state.shapes[0] = sshape_element_range(&shp);
    sshape_build_sphere(&shp, &(sshape_sphere_t){ .radius = 0.44f, .slices = 48, .stacks = 24 });
    state.shapes[1] = sshape_element_range(&shp);
    sshape_build_box(&shp, &(sshape_box_t){ .width = 0.53f, .height = 0.53f, .depth = 0.53f });
    state.shapes[2] = sshape_element_range(&shp);
    sshape_build_cylinder(&shp, &(sshape_cylinder_t){ .radius = 0.26f, .height = 0.74f, .slices = 48 });
    state.shapes[3] = sshape_element_range(&shp);
    sshape_build_torus(&shp, &(sshape_torus_t){ .radius = 0.36f, .ring_radius = 0.025f, .sides = 24, .rings = 48 });
    state.shapes[4] = sshape_element_range(&shp);
    sshape_build_cylinder(&shp, &(sshape_cylinder_t){ .radius = 0.42f, .height = 0.3f, .slices = 6 });
    state.shapes[5] = sshape_element_range(&shp);
    assert(shp.valid);

    const sg_buffer_desc vbuf_desc = sshape_vertex_buffer_desc(&shp);
    const sg_buffer_desc ibuf_desc = sshape_index_buffer_desc(&shp);
    state.bind.vertex_buffers[0] = sg_make_buffer(&vbuf_desc);
    state.bind.index_buffer = sg_make_buffer(&ibuf_desc);

    const sg_pipeline_desc base = {
        .shader = sg_make_shader(stencilref_shader_desc(sg_query_backend())),
        .layout = {
            .buffers[0] = sshape_vertex_buffer_layout_state(&shp),
            .attrs = {
                [ATTR_stencilref_position] = sshape_position_vertex_attr_state(&shp),
                [ATTR_stencilref_normal] = sshape_normal_vertex_attr_state(&shp),
                [ATTR_stencilref_texcoord] = sshape_texcoord_vertex_attr_state(&shp),
            },
        },
        .index_type = SG_INDEXTYPE_UINT16,
        .cull_mode = SG_CULLMODE_BACK,
        .depth = {
            .compare = SG_COMPAREFUNC_LESS_EQUAL,
            .write_enabled = true,
        },
    };
    sg_pipeline_desc desc = base;
    desc.label = "frame-pipeline";
    state.pip.frame = sg_make_pipeline(&desc);

    // mask pipeline: write only the stencil ref
    desc = base;
    desc.label = "mask-pipeline";
    desc.colors[0].write_mask = SG_COLORMASK_NONE;
    desc.depth = (sg_depth_state){ .compare = SG_COMPAREFUNC_ALWAYS, .write_enabled = false };
    desc.stencil = (sg_stencil_state){
        .enabled = true,
        .front = { .compare = SG_COMPAREFUNC_ALWAYS, .pass_op = SG_STENCILOP_REPLACE },
        .write_mask = 0xFF,
    };
    state.pip.mask = sg_make_pipeline(&desc);

    // 'rooms': draw where stencil buffer value is equal to stencil-ref
    // one variant is for stencil-off, the other for stencil-on
    for (int i = 0; i < 2; i++) {
        desc = base;
        if (i == 1) {
            desc.stencil = (sg_stencil_state){
                .enabled = true,
                .front.compare = SG_COMPAREFUNC_EQUAL,
                .back.compare = SG_COMPAREFUNC_EQUAL,
                .read_mask = 0xFF,
            };
        }
        desc.label = (i == 0) ? "shapes-pip-0" : "shapes-pip-1";
        state.pip.shapes[i] = sg_make_pipeline(&desc);
        // inner walls
        desc.cull_mode = SG_CULLMODE_FRONT;
        desc.label = (i == 0) ? "walls-pip-0" : "walls-pip-1";
        state.pip.walls[i] = sg_make_pipeline(&desc);
    }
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
        .sample_count = 4,
        // NOTE: need to explicitly enable depth-stencil
        .depth_format = SAPP_PIXELFORMAT_DEPTH_STENCIL,
        .window_title = "stencilref-sapp.c",
        .icon.sokol_default = true,
        .logger.func = slog_func,
    };
}
