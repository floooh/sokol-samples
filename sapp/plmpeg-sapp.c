//------------------------------------------------------------------------------
//  plmpeg-sapp.c
//
//  Video streaming via
//  https://github.com/phoboslab/pl_mpeg
//  ...and sokol_fetch.h for streaming the video data.
//
//  The video file is streamed in fixed-size blocks via sokol_fetch.h, decoded
//  via plmpeg into 3 per-channel images and audio samples, and rendered via
//  sokol_gfx.h and sokol_audio.h.
//
//  Download buffers are organized in a circular queue, buffers with downloaded
//  data are enqueued, and the video decoder dequeues buffers as needed.
//
//  Downloading will be paused if the circular buffer queue is full, and
//  decoding will be paused if the queue is empty.
//
//  KNOWN ISSUES:
//  - If you get bad audio playback artefacts, the reason is most likely
//    that the audio playback device doesn't support the video's audio
//    sample rate (44.1 kHz). This example doesn't contain a sample-rate converter.
//------------------------------------------------------------------------------
#define VECMATH_GENERICS
#include "vecmath/vecmath.h"
#include "sokol_gfx.h"
#include "sokol_app.h"
#include "sokol_audio.h"
#include "sokol_fetch.h"
#include "sokol_log.h"
#include "sokol_glue.h"
#include "dbgui/dbgui.h"
#include "plmpeg-sapp.glsl.h"
#define PL_MPEG_IMPLEMENTATION
#if defined(__GNUC__) || defined(__clang__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-parameter"
#pragma GCC diagnostic ignored "-Wshift-negative-value"
#pragma GCC diagnostic ignored "-Wsign-conversion"
#endif
#include "pl_mpeg/pl_mpeg.h"
#if defined(__GNUC__) || defined(__clang__)
#pragma GCC diagnostic pop
#endif
#include <assert.h>
#include "util/fileutil.h"

static const char* filename = "bjork-all-is-full-of-love.mpg";

// statically allocated streaming buffers
#define BUFFER_SIZE (1024*1024)
#define CHUNK_SIZE (128*1024)
#define NUM_BUFFERS (4)
static uint8_t buf[NUM_BUFFERS][BUFFER_SIZE];

// a simple ring buffer for the circular buffer queue
#define RING_NUM_SLOTS (NUM_BUFFERS+1)
typedef struct {
    uint32_t head;
    uint32_t tail;
    int buf[RING_NUM_SLOTS];
} ring_t;
static bool ring_empty(const ring_t* rb);
static bool ring_full(const ring_t* rb);
static uint32_t ring_count(const ring_t* rb);
static void ring_enqueue(ring_t* rb, int val);
static int ring_dequeue(ring_t* rb);

// a vertex with position, normal and texcoords
typedef struct {
    float x, y, z;
    float nx, ny, nz;
    float u, v;
} vertex_t;

// application state
static struct {
    plm_t* plm;
    plm_buffer_t* plm_buffer;
    plm_frame_t* plm_last_frame;
    sg_pipeline pip;
    sg_bindings bind;
    sg_pass_action pass_action;
    struct {
        int width;
        int height;
        sg_image img;
    } images[3];
    ring_t free_buffers;
    ring_t full_buffers;
    int cur_download_buffer;
    int cur_read_buffer;
    uint32_t cur_read_pos;
    float ry;
    uint64_t cur_frame;
} state;

// sokol-fetch callback
static void fetch_callback(const sfetch_response_t* response);
// plmpeg's data loading callback
static void plmpeg_load_callback(plm_buffer_t* buf, void* user);
// plmpeg's callback when a video frame is ready
static void video_cb(plm_t *mpeg, plm_frame_t *frame, void *user);
// plmpeg's callback when audio data is ready
static void audio_cb(plm_t *mpeg, plm_samples_t *samples, void *user);
// upload decoded image data into sokol-gfx image object
static void upload_image_data(void);

// the sokol-app init-callback
static void init(void) {

    // setup circular queues of "free" and "full" buffers
    for (int i = 0; i < NUM_BUFFERS; i++) {
        ring_enqueue(&state.free_buffers, i);
    }
    state.cur_download_buffer = ring_dequeue(&state.free_buffers);
    state.cur_read_buffer = -1;

    // setup sokol-fetch and start fetching the file, once the first two buffers
    // have been filled with data, setup pl_mpeg (this happens down in the frame callback)
    sfetch_setup(&(sfetch_desc_t){
        .max_requests = 1,
        .num_channels = 1,
        .num_lanes = 1,
        .android.asset_manager = sapp_android_get_asset_manager(),
        .logger.func = slog_func,
    });
    char path_buf[512];
    sfetch_send(&(sfetch_request_t){
        .path = fileutil_get_path(filename, path_buf, sizeof(path_buf)),
        .callback = fetch_callback,
        .buffer = SFETCH_RANGE(buf[state.cur_download_buffer]),
        .chunk_size = CHUNK_SIZE
    });

    // initialize sokol-gfx
    sg_setup(&(sg_desc){
        .environment = sglue_environment(),
        .logger.func = slog_func,
    });
    _dbgui_setup();

    // vertex-, index-buffer, shader, pipeline and a sampler object
    const vertex_t vertices[] = {
        /* pos         normal    uvs */
        { -1, -1, -1,  0, 0,-1,  1, 1 },
        {  1, -1, -1,  0, 0,-1,  0, 1 },
        {  1,  1, -1,  0, 0,-1,  0, 0 },
        { -1,  1, -1,  0, 0,-1,  1, 0 },

        { -1, -1,  1,  0, 0, 1,  0, 1 },
        {  1, -1,  1,  0, 0, 1,  1, 1 },
        {  1,  1,  1,  0, 0, 1,  1, 0 },
        { -1,  1,  1,  0, 0, 1,  0, 0 },

        { -1, -1, -1, -1, 0, 0,  0, 1 },
        { -1,  1, -1, -1, 0, 0,  0, 0 },
        { -1,  1,  1, -1, 0, 0,  1, 0 },
        { -1, -1,  1, -1, 0, 0,  1, 1 },

        {  1, -1, -1,  1, 0, 0,  1, 1 },
        {  1,  1, -1,  1, 0, 0,  1, 0 },
        {  1,  1,  1,  1, 0, 0,  0, 0 },
        {  1, -1,  1,  1, 0, 0,  0, 1 },
    };
    state.bind.vertex_buffers[0] = sg_make_buffer(&(sg_buffer_desc){
        .data = SG_RANGE(vertices),
        .label = "vertices",
    });

    const uint16_t indices[] = {
        0, 1, 2,  0, 2, 3,
        6, 5, 4,  7, 6, 4,
        8, 9, 10,  8, 10, 11,
        14, 13, 12,  15, 14, 12,
    };
    state.bind.index_buffer = sg_make_buffer(&(sg_buffer_desc){
        .usage.index_buffer = true,
        .data = SG_RANGE(indices),
        .label = "indices",
    });

    state.pip = sg_make_pipeline(&(sg_pipeline_desc){
        .layout.attrs = {
            [ATTR_plmpeg_pos].format = SG_VERTEXFORMAT_FLOAT3,
            [ATTR_plmpeg_normal].format = SG_VERTEXFORMAT_FLOAT3,
            [ATTR_plmpeg_texcoord].format = SG_VERTEXFORMAT_FLOAT2
        },
        .shader = sg_make_shader(plmpeg_shader_desc(sg_query_backend())),
        .index_type = SG_INDEXTYPE_UINT16,
        .cull_mode = SG_CULLMODE_NONE,
        .depth = {
            .compare = SG_COMPAREFUNC_LESS_EQUAL,
            .write_enabled = true
        },
        .label = "pipeline",
    });

    state.bind.samplers[SMP_smp] = sg_make_sampler(&(sg_sampler_desc){
        .min_filter = SG_FILTER_LINEAR,
        .mag_filter = SG_FILTER_LINEAR,
        .wrap_u = SG_WRAP_CLAMP_TO_EDGE,
        .wrap_v = SG_WRAP_CLAMP_TO_EDGE,
        .label = "sampler",
    });

    state.pass_action = (sg_pass_action) {
        .colors[0] = { .load_action = SG_LOADACTION_CLEAR, .clear_value = { 0.0f, 0.569f, 0.918f, 1.0f } }
    };

    // NOTE: texture creation is deferred until first frame is decoded
}

// the sokol-app frame callback (video decoding and rendering)
static void frame(void) {
    state.cur_frame++;

    // pump the sokol-fetch message queues
    sfetch_dowork();

    // stop decoding if there's not at least one buffer of downloaded
    // data ready, to allow slow downloads to catch up
    if (state.plm) {
        if (!ring_empty(&state.full_buffers)) {
            plm_decode(state.plm, sapp_frame_duration());
        }
    }
    // initialize plmpeg once two buffers are filled with data
    else if (ring_count(&state.full_buffers) == 2) {
        state.plm_buffer = plm_buffer_create_with_capacity(BUFFER_SIZE);
        plm_buffer_set_load_callback(state.plm_buffer, plmpeg_load_callback, 0);
        state.plm = plm_create_with_buffer(state.plm_buffer, true);
        assert(state.plm);
        plm_set_video_decode_callback(state.plm, video_cb, 0);
        plm_set_audio_decode_callback(state.plm, audio_cb, 0);
        plm_set_loop(state.plm, true);
        plm_set_audio_enabled(state.plm, true, 0);
        plm_set_audio_lead_time(state.plm, 0.25);
        if (plm_get_num_audio_streams(state.plm) > 0) {
            saudio_setup(&(saudio_desc){
                .sample_rate = plm_get_samplerate(state.plm),
                .buffer_frames = 4096,
                .num_packets = 256,
                .num_channels = 2,
                .logger.func = slog_func,
            });
        }
    }

    // compute model-view-projection matrix for vertex shader
    const mat44_t proj = mat44_perspective_fov_rh(vm_radians(60.0f), sapp_widthf()/sapp_heightf(), 0.01f, 10.0f);
    const mat44_t view = mat44_look_at_rh(vec3(0.0f, 0.0, 5.0f), vec3(0.0f, 0.0f, 0.0f), vec3(0.0f, 1.0f, 0.0f));
    const mat44_t view_proj = vm_mul(view, proj);
    state.ry += -0.1f * 60.0f * (float)sapp_frame_duration();
    const mat44_t model = mat44_rotation_y(vm_radians(state.ry));
    const vs_params_t vs_params = { .mvp = vm_mul(model, view_proj) };

    // upload current image data
    upload_image_data();

    // start rendering, but not before the first video frame has been decoded into textures
    _dbgui_update();
    sg_begin_pass(&(sg_pass){ .action = state.pass_action, .swapchain = sglue_swapchain() });
    if (state.bind.views[0].id != SG_INVALID_ID) {
        sg_apply_pipeline(state.pip);
        sg_apply_bindings(&state.bind);
        sg_apply_uniforms(UB_vs_params, &SG_RANGE(vs_params));
        sg_draw(0, 24, 1);
    }
    _dbgui_draw();
    sg_end_pass();
    sg_commit();
}

// the sokol-sapp cleanup callback
static void cleanup(void) {
    _dbgui_shutdown();
    if (state.plm_buffer) {
        plm_buffer_destroy(state.plm_buffer);
    }
    sg_shutdown();
}

// (re-)create a video plane texture on demand
static void validate_texture(int slot, plm_plane_t* plane, const char* img_label, const char* view_label) {
    if ((state.images[slot].width != (int)plane->width) ||
        (state.images[slot].height != (int)plane->height))
    {
        state.images[slot].width = (int)plane->width;
        state.images[slot].height = (int)plane->height;

        // NOTE: it's ok to call sg_destroy_image() with SG_INVALID_ID
        sg_destroy_image(state.images[slot].img);
        state.images[slot].img = sg_make_image(&(sg_image_desc){
            .width = (int)plane->width,
            .height = (int)plane->height,
            .pixel_format = SG_PIXELFORMAT_R8,
            .usage.write_transient = true,
            .label = img_label,
        });

        // recreate associated view
        sg_destroy_view(state.bind.views[slot]);
        state.bind.views[slot] = sg_make_view(&(sg_view_desc){
            .texture = { .image = state.images[slot].img },
            .label = view_label,
        });
    }
}

static void upload_image_frame(int slot, plm_plane_t* plane) {
    sg_write_image_transient(&(sg_write_image_desc){
        .src.data = {
            .ptr = plane->data,
            .size = plane->width * plane->height * sizeof(uint8_t)
        },
        .dst.image = state.images[slot].img,
    });
}

// upload texture data into sokol-gfx texture, must be called each frame
static void upload_image_data(void) {
    if (state.plm_last_frame) {
        upload_image_frame(VIEW_tex_y, &state.plm_last_frame->y);
        upload_image_frame(VIEW_tex_cb, &state.plm_last_frame->cb);
        upload_image_frame(VIEW_tex_cr, &state.plm_last_frame->cr);
    }
}

// the pl_mpeg video callback, copies decoded video data into textures
static void video_cb(plm_t* mpeg, plm_frame_t* frame, void* user) {
    (void)mpeg; (void)user;
    // all allocations in plmpeg are sticky, so storing the pointer is safe
    state.plm_last_frame = frame;
    validate_texture(VIEW_tex_y, &frame->y, "image-y", "texview-y");
    validate_texture(VIEW_tex_cb, &frame->cb, "image-cb", "texview-cb");
    validate_texture(VIEW_tex_cr, &frame->cr, "image-cr", "texview-cr");
}

// the pl_mpeg audio callback, forwards decoded audio samples to sokol-audio
static void audio_cb(plm_t* mpeg, plm_samples_t* samples, void* user) {
    (void)mpeg; (void)user;
    saudio_push(samples->interleaved, (int)samples->count);
}

// the sokol-fetch response callback
static void fetch_callback(const sfetch_response_t* response) {
    // current download buffer has been filled with data...
    if (response->fetched) {
        // put the download buffer into the "full_buffers" queue
        ring_enqueue(&state.full_buffers, state.cur_download_buffer);
        if (ring_full(&state.full_buffers) || ring_empty(&state.free_buffers)) {
            // all buffers in use, need to wait for the video decoding to catch up
            sfetch_pause(response->handle);
        }
        else {
            // ...otherwise start streaming into the next free buffer
            state.cur_download_buffer = ring_dequeue(&state.free_buffers);
            sfetch_unbind_buffer(response->handle);
            sfetch_bind_buffer(response->handle, SFETCH_RANGE(buf[state.cur_download_buffer]));
        }
    }
    else if (response->paused) {
        // this handles a paused download, and continues it once the video
        // decoding has caught up
        if (!ring_empty(&state.free_buffers)) {
            state.cur_download_buffer = ring_dequeue(&state.free_buffers);
            sfetch_unbind_buffer(response->handle);
            sfetch_bind_buffer(response->handle, SFETCH_RANGE(buf[state.cur_download_buffer]));
            sfetch_continue(response->handle);
        }
    }
}

// the plmpeg load callback, this is called when plmpeg needs new data,
// this takes buffers loaded with video data from the "full-queue"
// as needed
static void plmpeg_load_callback(plm_buffer_t* self, void* user) {
    (void)user;
    if (state.cur_read_buffer == -1) {
        state.cur_read_buffer = ring_dequeue(&state.full_buffers);
        state.cur_read_pos = 0;
    }
    plm_buffer_discard_read_bytes(self);
    uint32_t bytes_wanted = (uint32_t) (self->capacity - self->length);
    uint32_t bytes_available = BUFFER_SIZE - state.cur_read_pos;
    uint32_t bytes_to_copy = (bytes_wanted > bytes_available) ? bytes_available : bytes_wanted;
    uint8_t* dst = self->bytes + self->length;
    const uint8_t* src = &buf[state.cur_read_buffer][state.cur_read_pos];
    memcpy(dst, src, bytes_to_copy);
    self->length += bytes_to_copy;
    state.cur_read_pos += bytes_to_copy;
    if (state.cur_read_pos == BUFFER_SIZE) {
        ring_enqueue(&state.free_buffers, state.cur_read_buffer);
        state.cur_read_buffer = -1;
    }
}

// sokol-app entry function
sapp_desc sokol_main(int argc, char* argv[]) {
    (void)argc; (void)argv;
    return (sapp_desc) {
        .init_cb = init,
        .frame_cb = frame,
        .cleanup_cb = cleanup,
        .event_cb = _dbgui_event,
        .width = 960,
        .height = 540,
        .sample_count = 4,
        .window_title = "plmpeg-sapp.c",
        .icon.sokol_default = true,
        .logger.func = slog_func,
    };
}

//=== a simple ring buffer implementation ====================================*/
static uint32_t ring_wrap(uint32_t i) {
    return i % RING_NUM_SLOTS;
}

static bool ring_full(const ring_t* rb) {
    return ring_wrap(rb->head + 1) == rb->tail;
}

static bool ring_empty(const ring_t* rb) {
    return rb->head == rb->tail;
}

static uint32_t ring_count(const ring_t* rb) {
    uint32_t count;
    if (rb->head >= rb->tail) {
        count = rb->head - rb->tail;
    }
    else {
        count = (rb->head + RING_NUM_SLOTS) - rb->tail;
    }
    return count;
}

static void ring_enqueue(ring_t* rb, int val) {
    assert(!ring_full(rb));
    rb->buf[rb->head] = val;
    rb->head = ring_wrap(rb->head + 1);
}

static int ring_dequeue(ring_t* rb) {
    assert(!ring_empty(rb));
    int slot_id = rb->buf[rb->tail];
    rb->tail = ring_wrap(rb->tail + 1);
    return slot_id;
}
