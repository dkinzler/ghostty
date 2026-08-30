#include <errno.h>
#include <fcntl.h>
#include <linux/memfd.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/syscall.h>
#include <unistd.h>

#include <wayland-client.h>

#include "ext-image-copy-capture-v1-client-protocol.h"
#include "ext-image-capture-source-v1-client-protocol.h"

// Note:
// This was mostly AI generated with some manual changes.
// Most of the comments are by myself, but based on AI explanations
// of what is going on, since I don't know too much about graphics
// stuff in general.

// Basically a connection to the Wayland server/compositor.
static struct wl_display *display;
// A wrapper/object for shared memory that this program and the
// compositor can use, so we don't have to copy large image data
// back and forth.
static struct wl_shm *shm;
// A display/output device, can think of it as a "monitor", although
// the abstraction probably covers more cases. We need to capture
// the output on which the terminal window is shown.
static struct wl_output *output;

// Capture manager creates capture sessions. 
static struct ext_image_copy_capture_manager_v1 *capture_manager;
// A capture session is a persistent connection/communication channel
// for a capture source. A capture source defines what you want to
// capture e.g. a specific output but there are also other capture
// sources like e.g. a particular window.
//
// The session provides you with a set of constraints like the
// buffer size you will need, the pixel format etc. E.g. XRGB8888
// is one particular format consisting of 4 bytes.
static struct ext_image_copy_capture_session_v1 *session;

static struct ext_output_image_capture_source_manager_v1 *output_source_manager;

// The constraints we get from the session, so we know what kind
// of buffer to set up.
static uint32_t width;
static uint32_t height;
static uint32_t format;
static int session_done;

// SHM buffer that the compositor writes into and we read from.
// Will contain the actual pixel data.
static struct wl_buffer *buffer;
static void *buffer_data;
static size_t buffer_size;
static int buffer_stride;

// Frame represents a single capture operation. Sessions are long-lived,
// you can use the same one to get multiple frames. For this protocol
// there can only be one frame per session at a time. So we create a frame
// attach the SHM buffer, eventually we get the pixels and then destroy
// the frame.
static struct ext_image_copy_capture_frame_v1 *frame;
static int frame_ready;
static int frame_failed;

// Presentation timestamp sent by the compositor.
// It gets sent as seconds + nanoseconds. We have
// transformed that to nanoseconds here already.
static uint64_t presentation_ts;

enum state {
    STATE_BLACK,
    STATE_WHITE,
};

struct sample {
    uint64_t timestamp_ns;
    enum state state;
};

#define MAX_SAMPLES 1000

static struct sample samples[MAX_SAMPLES];
static size_t sample_count = 0;

static int
create_memfd(size_t size)
{
    int fd = syscall(SYS_memfd_create, "screen-capture", MFD_CLOEXEC);

    if (fd < 0) {
        perror("memfd_create");
        exit(EXIT_FAILURE);
    }

    if (ftruncate(fd, size) < 0) {
        perror("ftruncate");
        close(fd);
        exit(EXIT_FAILURE);
    }

    return fd;
}


// Initializes the SHM buffer.
static void
create_buffer(void)
{
     // Use XRGB8888, which is 4 bytes per pixel.
    buffer_stride = width * 4;
    buffer_size = (size_t)buffer_stride * height;

    int fd = create_memfd(buffer_size);

    buffer_data = mmap(
        NULL,
        buffer_size,
        PROT_READ | PROT_WRITE,
        MAP_SHARED,
        fd,
        0
    );

    if (buffer_data == MAP_FAILED) {
        perror("mmap");
        close(fd);
        exit(EXIT_FAILURE);
    }

    struct wl_shm_pool *pool =
        wl_shm_create_pool(shm, fd, buffer_size);

    buffer = wl_shm_pool_create_buffer(
        pool,
        0,
        width,
        height,
        buffer_stride,
        format
    );

    wl_shm_pool_destroy(pool);
    close(fd);

    if (!buffer) {
        fprintf(stderr, "Failed to create wl_buffer\n");
        exit(EXIT_FAILURE);
    }
}


// Callbacks for session constraints.
static void
session_buffer_size(
    void *data,
    struct ext_image_copy_capture_session_v1 *session_obj,
    uint32_t w,
    uint32_t h)
{
    (void)data;
    (void)session_obj;

    width = w;
    height = h;

    // printf("buffer size: %ux%u\n", width, height);
}

static void
session_dmabuf_device(
    void *data,
    struct ext_image_copy_capture_session_v1 *session,
    struct wl_array *device)
{
    (void)data;
    (void)session;
    (void)device;
}

static void
session_dmabuf_format(
    void *data,
    struct ext_image_copy_capture_session_v1 *session,
    uint32_t format,
    struct wl_array *modifiers)
{
    (void)data;
    (void)session;
    (void)format;
    (void)modifiers;
}

static void
session_stopped(
    void *data,
    struct ext_image_copy_capture_session_v1 *session)
{
    (void)data;
    (void)session;

    fprintf(stderr, "Capture session stopped\n");
    exit(EXIT_FAILURE);
}


static void
session_shm_format(
    void *data,
    struct ext_image_copy_capture_session_v1 *session_obj,
    uint32_t fmt)
{
    (void)data;
    (void)session_obj;

    // printf("SHM format: 0x%x\n", fmt);

    // Prefer XRGB8888.
    // We may receive several shm_format events, so simply remember
    // XRGB8888 if it is advertised.
    if (fmt == WL_SHM_FORMAT_XRGB8888)
        format = fmt;
}


static void
mark_session_done(
    void *data,
    struct ext_image_copy_capture_session_v1 *session_obj)
{
    (void)data;
    (void)session_obj;

    session_done = 1;
}

// Listener for session events.
static const struct ext_image_copy_capture_session_v1_listener
session_listener = {
    .shm_format = session_shm_format,
    .dmabuf_device = session_dmabuf_device,
    .dmabuf_format = session_dmabuf_format,
    .buffer_size = session_buffer_size,
    .done = mark_session_done,
    .stopped = session_stopped,
};

// Frame listener callbacks.
// Transform might be non-zero if the captured image was transformed,
// e.g. if the display is rotated or similar. We can probably ignore
// this for our purposes.
static void
frame_transform(
    void *data,
    struct ext_image_copy_capture_frame_v1 *frame_obj,
    uint32_t transform)
{
    (void)data;
    (void)frame_obj;

    // printf("transform: %u\n", transform);
}

// Damage = which part of the captured buffer was actually
// updated. E.g. just a small part of the screen migth have
// changed.
static void
frame_damage(
    void *data,
    struct ext_image_copy_capture_frame_v1 *frame_obj,
    int32_t x,
    int32_t y,
    int32_t w,
    int32_t h)
{
    (void)data;
    (void)frame_obj;

    // printf("damage: %d,%d %ux%u\n", x, y, w, h);
}


static void
frame_presentation_time(
    void *data,
    struct ext_image_copy_capture_frame_v1 *frame_obj,
    uint32_t tv_sec_hi,
    uint32_t tv_sec_lo,
    uint32_t tv_nsec)
{
    (void)data;
    (void)frame_obj;

    uint64_t sec =
        ((uint64_t)tv_sec_hi << 32) | tv_sec_lo;

    presentation_ts = sec*1000000000ULL + tv_nsec;

    // printf(
    //     "presentation time: %llu\n",
    //     (unsigned long long)presentation_ts
    // );
}

// Ready tells us that it is safe to read the SHM buffer.
static void
frame_ready_event(
    void *data,
    struct ext_image_copy_capture_frame_v1 *frame_obj)
{
    (void)data;
    (void)frame_obj;

    frame_ready = 1;
}


static void
frame_failed_event(
    void *data,
    struct ext_image_copy_capture_frame_v1 *frame_obj,
    uint32_t reason)
{
    (void)data;
    (void)frame_obj;

    fprintf(stderr, "capture failed: reason=%u\n", reason);

    frame_failed = 1;
}


// Callbacks for frame events.
static const struct ext_image_copy_capture_frame_v1_listener
frame_listener = {
    .transform = frame_transform,
    .damage = frame_damage,
    .presentation_time = frame_presentation_time,
    .ready = frame_ready_event,
    .failed = frame_failed_event,
};


static void
registry_global(
    void *data,
    struct wl_registry *registry,
    uint32_t name,
    const char *interface,
    uint32_t version)
{
    (void)data;

    if (strcmp(interface, wl_shm_interface.name) == 0) {

        shm = wl_registry_bind(
            registry,
            name,
            &wl_shm_interface,
            1
        );

    } else if (strcmp(interface, wl_output_interface.name) == 0) {

        // For now just use the first output.
        if (!output) {
            output = wl_registry_bind(
                registry,
                name,
                &wl_output_interface,
                version < 4 ? version : 4
            );
        }

    } else if (
        strcmp(
            interface,
            ext_image_copy_capture_manager_v1_interface.name
        ) == 0
    ) {

        capture_manager = wl_registry_bind(
            registry,
            name,
            &ext_image_copy_capture_manager_v1_interface,
            version < 1 ? version : 1
        );

    } else if (
        strcmp(
            interface,
            ext_output_image_capture_source_manager_v1_interface.name
        ) == 0
    ) {

        output_source_manager = wl_registry_bind(
            registry,
            name,
            &ext_output_image_capture_source_manager_v1_interface,
            version < 1 ? version : 1
        );
    }
}


static void
registry_global_remove(
    void *data,
    struct wl_registry *registry,
    uint32_t name)
{
    (void)data;
    (void)registry;
    (void)name;
}


static const struct wl_registry_listener registry_listener = {
    .global = registry_global,
    .global_remove = registry_global_remove,
};


int
main(void)
{
    // Connect to Wayland compositor. Communication generally happens
    // asychnronously, you request something and later get an event
    // which triggers callback functions you register. You usually
    // register callbacks by providing a listener struct that contains
    // function pointers as fields. See e.g. the global "registry_listener"
    // variable.
    display = wl_display_connect(NULL);

    if (!display) {
        fprintf(stderr, "Failed to connect to Wayland compositor\n");
        return EXIT_FAILURE;
    }

    // Registry tells us which interfaces/services/protocols the
    // compositor supports.
    struct wl_registry *registry =
        wl_display_get_registry(display);

    // Listener function "registry_global" will be called for
    // the various available Wayland objects that we need like
    // wl_shm, wl_output, ext_image_copy_capture_manager_v1 etc.
    // Think of objects like handles/interfaces/an API to objects
    // on the compositor side.
    wl_registry_add_listener(
        registry,
        &registry_listener,
        NULL
    );

    // Wait to receive all the registry globals.
    if (wl_display_roundtrip(display) < 0) {
        fprintf(stderr, "Wayland roundtrip failed\n");
        return EXIT_FAILURE;
    }

    // Check that all the globals we need are available.
    if (!shm) {
        fprintf(stderr, "wl_shm unavailable\n");
        return EXIT_FAILURE;
    }

    if (!output) {
        fprintf(stderr, "No wl_output found\n");
        return EXIT_FAILURE;
    }

    if (!capture_manager) {
        fprintf(
            stderr,
            "ext-image-copy-capture-v1 unavailable\n"
        );
        return EXIT_FAILURE;
    }

    if (!output_source_manager) {
        fprintf(
            stderr,
            "ext-output-image-capture-source-v1 unavailable\n"
        );
        return EXIT_FAILURE;
    }

    // Create an image capture source representing the first monitor.
    struct ext_image_capture_source_v1 *source =
        ext_output_image_capture_source_manager_v1_create_source(
            output_source_manager,
            output
        );

    if (!source) {
        fprintf(stderr, "Failed to create capture source\n");
        return EXIT_FAILURE;
    }

    // Create the capture session.
    // options = 0 means don't paint the cursor.
    session =
        ext_image_copy_capture_manager_v1_create_session(
            capture_manager,
            source,
            0
        );

    ext_image_copy_capture_session_v1_add_listener(
        session,
        &session_listener,
        NULL
    );

    // Wait for session constraints.
    // Without calling wl_display_dispatch our listener callbacks
    // won't run. Can think of it as moving the event loop along.
    while (!session_done) {
        if (wl_display_dispatch(display) < 0) {
            fprintf(stderr, "Wayland connection failed\n");
            return EXIT_FAILURE;
        }
    }

    if (format != WL_SHM_FORMAT_XRGB8888) {
        fprintf(
            stderr,
            "Compositor did not advertise XRGB8888\n"
        );
        return EXIT_FAILURE;
    }

    // printf(
    //     "Using XRGB8888, %ux%u\n",
    //     width,
    //     height
    // );

    create_buffer();

    // Initial state is black.
    enum state current_state = STATE_BLACK;

    for (;;) {
        frame_ready = false;
        frame_failed = false;

        frame = ext_image_copy_capture_session_v1_create_frame(session);

        if (frame == NULL) {
            fprintf(stderr, "Failed to create capture frame\n");
            break;
        }

        // Add frame listener callbacks.
        if (ext_image_copy_capture_frame_v1_add_listener(
                frame, &frame_listener, NULL) < 0) {
            fprintf(stderr, "Failed to add frame listener\n");
            break;
        }

        // Attach our SHM buffer to the frame so compositor knows where to
        // write the pixel data.
        ext_image_copy_capture_frame_v1_attach_buffer(
            frame,
            buffer
        );

        // Tell the compositor that the entire buffer should be captured.
        ext_image_copy_capture_frame_v1_damage_buffer(
            frame,
            0, 0,
            width,
            height
        );

        // Request the capture.
        ext_image_copy_capture_frame_v1_capture(frame);

        // Wait until the compositor sends ready/failed.
        while (!frame_ready && !frame_failed) {
            if (wl_display_dispatch(display) < 0) {
                fprintf(stderr, "Wayland connection lost\n");
                return 1;
            }
        }

        if (frame_failed) {
            ext_image_copy_capture_frame_v1_destroy(frame);
            break;
        }

        // The buffer now contains the captured frame.
        uint8_t *pixels = buffer_data;

        // Assume the target region will be at the top left 
        // of the screen. Let's take the pixel at height=100
        // and width=20. We choose the height a bit higher so
        // that we don't fail e.g. if the status bar is active.
        size_t offset = (100*width + 20)*4;

        // Check if pixel value changed and if so record a sample.
        bool is_white = pixels[offset + 0] > 200 &&
            pixels[offset + 1] > 200 &&
            pixels[offset + 2] > 200;

        enum state next_state = is_white ? STATE_WHITE : STATE_BLACK;

        if (next_state != current_state) {
            current_state = next_state;
            samples[sample_count++] = (struct sample) {
                .timestamp_ns = presentation_ts,
                .state = current_state,
            };
        }

        // The protocol says the frame object must be destroyed
        // after ready.
        ext_image_copy_capture_frame_v1_destroy(frame);

        // Make sure the destroy request is sent before creating
        // the next frame.
        wl_display_flush(display);

        if (sample_count == MAX_SAMPLES) {
            break;
        }
    }

    // Write output.
    for (int i = 0; i < MAX_SAMPLES; i++) {
        printf(
            "%u %s %lu\n",
            i,
            samples[i].state == STATE_BLACK ? "black" : "white",
            samples[i].timestamp_ns
        );
    }

    // Cleanup.
    ext_image_copy_capture_session_v1_destroy(session);
    ext_image_capture_source_v1_destroy(source);

    wl_buffer_destroy(buffer);
    munmap(buffer_data, buffer_size);

    ext_output_image_capture_source_manager_v1_destroy(
        output_source_manager
    );

    ext_image_copy_capture_manager_v1_destroy(
        capture_manager
    );

    wl_output_destroy(output);
    wl_shm_destroy(shm);
    wl_registry_destroy(registry);
    wl_display_disconnect(display);

    return EXIT_SUCCESS;
}
