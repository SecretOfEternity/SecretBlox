// PipeWire glue for SecretBlox (Linux): receives the video of one window from the ScreenCast portal's PipeWire node,
// in shared memory (works with every driver), and hands each frame to the caller. Plain C: the SPA pod builder
// macros are C99 and do not compile as C++.
#include <pipewire/pipewire.h>
#include <spa/param/video/format-utils.h>
#include <spa/param/buffers.h>
#include <spa/buffer/meta.h>
#include <spa/debug/types.h>
#include <string.h>
#include "pwcap.h"

static struct pw_loop* g_loop;
static struct pw_context* g_ctx;
static struct pw_core* g_core;
static struct pw_stream* g_stream;
static struct spa_hook g_streamListener, g_coreListener;
static struct spa_video_info_raw g_fmt;
static pwcap_frame_cb g_onFrame;
static pwcap_state_cb g_onState;
static void* g_user;
static int g_inited;

static void on_param_changed(void* data, uint32_t id, const struct spa_pod* param) {
    (void)data;
    if (!param || id != SPA_PARAM_Format) return;
    struct spa_video_info_raw info;
    if (spa_format_video_raw_parse(param, &info) < 0) return;
    g_fmt = info;
    uint8_t buf[1024];
    struct spa_pod_builder b = SPA_POD_BUILDER_INIT(buf, sizeof(buf));
    const struct spa_pod* params[3];
    // shared memory buffers only: no GPU buffer import needed, so it works the same on every driver
    params[0] = spa_pod_builder_add_object(&b, SPA_TYPE_OBJECT_ParamBuffers, SPA_PARAM_Buffers,
        SPA_PARAM_BUFFERS_buffers, SPA_POD_CHOICE_RANGE_Int(4, 2, 8),
        SPA_PARAM_BUFFERS_blocks, SPA_POD_Int(1),
        SPA_PARAM_BUFFERS_dataType, SPA_POD_CHOICE_FLAGS_Int((1 << SPA_DATA_MemFd) | (1 << SPA_DATA_MemPtr)));
    params[1] = spa_pod_builder_add_object(&b, SPA_TYPE_OBJECT_ParamMeta, SPA_PARAM_Meta,
        SPA_PARAM_META_type, SPA_POD_Id(SPA_META_Header),
        SPA_PARAM_META_size, SPA_POD_Int(sizeof(struct spa_meta_header)));
    params[2] = spa_pod_builder_add_object(&b, SPA_TYPE_OBJECT_ParamMeta, SPA_PARAM_Meta,
        SPA_PARAM_META_type, SPA_POD_Id(SPA_META_VideoCrop),
        SPA_PARAM_META_size, SPA_POD_Int(sizeof(struct spa_meta_region)));
    pw_stream_update_params(g_stream, params, 3);
}

static void on_state_changed(void* data, enum pw_stream_state old, enum pw_stream_state state, const char* error) {
    (void)data; (void)old;
    if (g_onState) g_onState(g_user, state == PW_STREAM_STATE_STREAMING ? 1 : state == PW_STREAM_STATE_PAUSED ? 2
                                     : state == PW_STREAM_STATE_ERROR || state == PW_STREAM_STATE_UNCONNECTED ? 0 : 3,
                             error ? error : pw_stream_state_as_string(state));
}

static void on_process(void* data) {
    (void)data;
    struct pw_buffer *b = NULL, *n;
    while ((n = pw_stream_dequeue_buffer(g_stream))) {   // only the newest frame matters
        if (b) pw_stream_queue_buffer(g_stream, b);
        b = n;
    }
    if (!b) return;
    struct spa_buffer* sb = b->buffer;
    struct spa_meta_header* h = spa_buffer_find_meta_data(sb, SPA_META_Header, sizeof(*h));
    int corrupted = h && (h->flags & SPA_META_HEADER_FLAG_CORRUPTED);
    struct spa_data* d = &sb->datas[0];
    if (!corrupted && d->data && d->chunk && d->chunk->size > 0 && g_onFrame) {
        int w = g_fmt.size.width, ht = g_fmt.size.height, stride = d->chunk->stride ? d->chunk->stride : w * 4;
        int cx = 0, cy = 0, cw = w, ch = ht;
        struct spa_meta_region* crop = spa_buffer_find_meta_data(sb, SPA_META_VideoCrop, sizeof(*crop));
        if (crop && spa_meta_region_is_valid(crop)) {
            cx = crop->region.position.x; cy = crop->region.position.y;
            cw = crop->region.size.width; ch = crop->region.size.height;
        }
        int bgr = g_fmt.format == SPA_VIDEO_FORMAT_BGRx || g_fmt.format == SPA_VIDEO_FORMAT_BGRA;
        g_onFrame(g_user, (const uint8_t*)d->data + d->chunk->offset, w, ht, stride, bgr, cx, cy, cw, ch);
    }
    pw_stream_queue_buffer(g_stream, b);
}

static const struct pw_stream_events kStreamEvents = {
    PW_VERSION_STREAM_EVENTS,
    .state_changed = on_state_changed,
    .param_changed = on_param_changed,
    .process = on_process,
};

static void on_core_error(void* data, uint32_t id, int seq, int res, const char* message) {
    (void)data; (void)seq;
    if (id == PW_ID_CORE && g_onState) g_onState(g_user, 0, message);
    (void)res;
}

static const struct pw_core_events kCoreEvents = {PW_VERSION_CORE_EVENTS, .error = on_core_error};

int pwcap_open(int fd, unsigned node, pwcap_frame_cb onFrame, pwcap_state_cb onState, void* user) {
    pwcap_close();
    if (!g_inited) { pw_init(NULL, NULL); g_inited = 1; }
    g_onFrame = onFrame; g_onState = onState; g_user = user;
    g_loop = pw_loop_new(NULL);
    if (!g_loop) return -1;
    pw_loop_enter(g_loop);
    g_ctx = pw_context_new(g_loop, NULL, 0);
    if (!g_ctx) return -1;
    g_core = pw_context_connect_fd(g_ctx, fd, NULL, 0);
    if (!g_core) return -1;
    pw_core_add_listener(g_core, &g_coreListener, &kCoreEvents, NULL);
    g_stream = pw_stream_new(g_core, "SecretBlox",
                             pw_properties_new(PW_KEY_MEDIA_TYPE, "Video", PW_KEY_MEDIA_CATEGORY, "Capture",
                                               PW_KEY_MEDIA_ROLE, "Screen", NULL));
    if (!g_stream) return -1;
    pw_stream_add_listener(g_stream, &g_streamListener, &kStreamEvents, NULL);
    uint8_t buf[1024];
    struct spa_pod_builder b = SPA_POD_BUILDER_INIT(buf, sizeof(buf));
    struct spa_rectangle def = SPA_RECTANGLE(1920, 1080), minR = SPA_RECTANGLE(1, 1), maxR = SPA_RECTANGLE(16384, 16384);
    struct spa_fraction defF = SPA_FRACTION(240, 1), minF = SPA_FRACTION(0, 1), maxF = SPA_FRACTION(1000, 1);
    const struct spa_pod* params[1];
    params[0] = spa_pod_builder_add_object(&b, SPA_TYPE_OBJECT_Format, SPA_PARAM_EnumFormat,
        SPA_FORMAT_mediaType, SPA_POD_Id(SPA_MEDIA_TYPE_video),
        SPA_FORMAT_mediaSubtype, SPA_POD_Id(SPA_MEDIA_SUBTYPE_raw),
        SPA_FORMAT_VIDEO_format, SPA_POD_CHOICE_ENUM_Id(5, SPA_VIDEO_FORMAT_BGRx, SPA_VIDEO_FORMAT_BGRx,
                                                        SPA_VIDEO_FORMAT_BGRA, SPA_VIDEO_FORMAT_RGBx, SPA_VIDEO_FORMAT_RGBA),
        SPA_FORMAT_VIDEO_size, SPA_POD_CHOICE_RANGE_Rectangle(&def, &minR, &maxR),
        SPA_FORMAT_VIDEO_framerate, SPA_POD_CHOICE_RANGE_Fraction(&defF, &minF, &maxF));
    if (pw_stream_connect(g_stream, PW_DIRECTION_INPUT, node,
                          PW_STREAM_FLAG_AUTOCONNECT | PW_STREAM_FLAG_MAP_BUFFERS, params, 1) < 0)
        return -1;
    return pw_loop_get_fd(g_loop);
}

void pwcap_iterate(void) {
    if (g_loop) pw_loop_iterate(g_loop, 0);
}

void pwcap_set_active(int on) {
    if (g_stream) pw_stream_set_active(g_stream, on);
}

int pwcap_is_open(void) { return g_stream != NULL; }

void pwcap_close(void) {
    if (g_stream) { pw_stream_destroy(g_stream); g_stream = NULL; }
    if (g_core) { pw_core_disconnect(g_core); g_core = NULL; }
    if (g_ctx) { pw_context_destroy(g_ctx); g_ctx = NULL; }
    if (g_loop) { pw_loop_leave(g_loop); pw_loop_destroy(g_loop); g_loop = NULL; }
}
