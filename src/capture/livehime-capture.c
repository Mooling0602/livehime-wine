/*
 * Host-side screen capture helper for the Wine DXGI bridge.
 *
 * It opens an xdg-desktop-portal ScreenCast session, connects to the returned
 * PipeWire node, and publishes the latest BGRA frame in /dev/shm so the Wine
 * dxgi implementation can hand it to OBS without sharing a Wine Unix library.
 */

#include <errno.h>
#include <dirent.h>
#include <fcntl.h>
#include <gio/gio.h>
#include <gio/gunixfdlist.h>
#include <pipewire/pipewire.h>
#include <signal.h>
#include <spa/param/buffers.h>
#include <spa/param/video/format-utils.h>
#include <spa/utils/hook.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/file.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#define CAPTURE_PATH "/dev/shm/livehime-capture.bin"
#define CAPTURE_SIZE (64u * 1024u * 1024u)
#define CAPTURE_MAGIC 0x3143484cu

struct capture_header
{
    uint32_t magic;
    uint32_t header_size;
    uint32_t width;
    uint32_t height;
    uint32_t stride;
    uint32_t format;
    volatile uint32_t sequence;
    uint32_t frame_size;
    /* CLOCK_MONOTONIC nanoseconds taken at publish time.  The DXVK side
     * converts this to the 100ns units DXGI expects for LastPresentTime. */
    uint64_t timestamp;
    /* Negotiated frame rate of the PipeWire stream; 0/0 when unknown. */
    uint32_t refresh_num;
    uint32_t refresh_den;
};

struct capture
{
    int fd;
    struct capture_header *header;
    uint8_t *data;
    size_t capacity;
    uint32_t width;
    uint32_t height;
    uint32_t stride;
    uint32_t format;
    uint32_t refresh_num;
    uint32_t refresh_den;
    uint64_t frames;
    uint64_t last_report;
};

struct portal
{
    GDBusConnection *connection;
    GMainLoop *loop;
    char *session_handle;
    char *restore_token;
    char *token_path;
    uint32_t node_id;
    int pipewire_fd;
    struct spa_hook stream_listener;
    struct pw_stream_events stream_events;
};

struct request_state
{
    GMainLoop *loop;
    uint32_t response;
    GVariant *results;
    gboolean done;
    gboolean timed_out;
    guint timeout_id;
};

static struct capture capture;
static volatile sig_atomic_t running = 1;
static int lock_fd = -1;

/* livehime-launch sets LIVEHIME_CAPTURE_FOLLOW=1 when it starts the helper.
 * Wine's launcher process exits as soon as the application is running, so the
 * helper tracks livehime.exe itself and stops once it is gone.  Manual runs
 * leave the variable unset and capture until they are stopped. */
#define FOLLOW_STARTUP_SECONDS 120
#define FOLLOW_GRACE_SECONDS 5
#define EXIT_GRACE_SECONDS 10

/* Collect the processes of the Windows application.  argv0 is matched instead
 * of the whole command line so shells and log tail commands that merely
 * mention the name are ignored.  The crash handler and other children also run
 * livehime.exe; they are skipped unless the caller wants every process. */
static int livehime_collect(pid_t *pids, int count, int include_children)
{
    DIR *dir;
    struct dirent *entry;
    int found = 0;

    dir = opendir("/proc");
    if (!dir)
        return 0;

    while (found < count && (entry = readdir(dir)) != NULL)
    {
        char path[64];
        char buffer[512];
        ssize_t length;
        size_t argv0_length;
        size_t offset;
        int helper = 0;
        int fd;

        if (entry->d_name[0] < '0' || entry->d_name[0] > '9')
            continue;

        snprintf(path, sizeof(path), "/proc/%s/cmdline", entry->d_name);
        fd = open(path, O_RDONLY);
        if (fd < 0)
            continue;
        length = read(fd, buffer, sizeof(buffer) - 1);
        close(fd);
        if (length <= 0)
            continue;
        buffer[length] = '\0';

        argv0_length = strnlen(buffer, (size_t)length);
        if (argv0_length < 12
                || strcasecmp(buffer + argv0_length - 12, "livehime.exe") != 0)
            continue;

        for (offset = argv0_length + 1; offset < (size_t)length; )
        {
            const char *arg = buffer + offset;
            size_t arg_length = strnlen(arg, (size_t)length - offset);

            if (strncmp(arg, "--livehime-type=", 17) == 0)
            {
                helper = 1;
                break;
            }
            offset += arg_length + 1;
        }
        if (helper && !include_children)
            continue;

        pids[found++] = (pid_t)strtol(entry->d_name, NULL, 10);
    }

    closedir(dir);
    return found;
}

static int livehime_running(void)
{
    pid_t pid;
    return livehime_collect(&pid, 1, 0) > 0;
}

/* Livehime occasionally finishes its own shutdown without the process going
 * away: the UI is gone and the log says "Application Exit", but Wine keeps the
 * process (and the prefix locks) alive.  Capture cannot follow a process that
 * never leaves, so the launcher passes the application log and the helper
 * treats a fresh exit marker as a real exit. */
static int exit_log_fd = -1;
static off_t exit_log_offset;

static int exit_log_open(const char *path)
{
    struct stat st;

    exit_log_fd = open(path, O_RDONLY | O_CLOEXEC);
    if (exit_log_fd < 0)
        return -1;
    if (fstat(exit_log_fd, &st) < 0)
    {
        close(exit_log_fd);
        exit_log_fd = -1;
        return -1;
    }
    exit_log_offset = st.st_size;
    return 0;
}

static int exit_log_seen(void)
{
    static const char marker[] = "--- Application Exit ---";
    char buffer[4096];
    struct stat st;
    off_t offset = exit_log_offset;
    ssize_t length;
    int seen = 0;

    if (exit_log_fd < 0)
        return 0;
    if (fstat(exit_log_fd, &st) < 0)
        return 0;
    if (st.st_size < offset)
        offset = 0;

    while (offset < st.st_size)
    {
        if (lseek(exit_log_fd, offset, SEEK_SET) < 0)
            break;
        length = read(exit_log_fd, buffer, sizeof(buffer) - 1);
        if (length <= 0)
            break;
        buffer[length] = '\0';
        if (strstr(buffer, marker))
            seen = 1;
        offset += length;
    }

    exit_log_offset = offset;
    return seen;
}

/* How long the portal may take to answer a request, in seconds.  The same
 * budget covers the method call and the Response signal. */
#define REQUEST_TIMEOUT_SECONDS 120

/* Keep a second helper from truncating the shared-memory file while the
 * first one is still talking to the portal. */
static int capture_lock(void)
{
    char *directory, *path;
    int fd;

    directory = g_build_filename(g_get_user_runtime_dir(), "livehime-capture", NULL);
    if (g_mkdir_with_parents(directory, 0700) < 0)
    {
        fprintf(stderr, "create runtime directory %s: %s\n", directory, strerror(errno));
        g_free(directory);
        return -1;
    }
    path = g_build_filename(directory, "lock", NULL);
    g_free(directory);

    fd = open(path, O_RDWR | O_CREAT, 0600);
    if (fd < 0)
    {
        fprintf(stderr, "open lock %s: %s\n", path, strerror(errno));
        g_free(path);
        return -1;
    }
    if (flock(fd, LOCK_EX | LOCK_NB) < 0)
    {
        if (errno == EWOULDBLOCK)
        {
            fprintf(stderr, "another livehime-capture is already running; exiting\n");
            close(fd);
            g_free(path);
            return 0;
        }
        fprintf(stderr, "lock %s: %s\n", path, strerror(errno));
        close(fd);
        g_free(path);
        return -1;
    }
    g_free(path);
    lock_fd = fd;
    return 1;
}

static void on_signal(int signo)
{
    (void)signo;
    running = 0;
}

static void load_restore_token(struct portal *portal)
{
    char *directory, *contents = NULL;

    directory = g_build_filename(g_get_user_state_dir(), "livehime-capture", NULL);
    g_mkdir_with_parents(directory, 0700);
    portal->token_path = g_build_filename(directory, "restore_token", NULL);
    g_free(directory);
    if (g_file_get_contents(portal->token_path, &contents, NULL, NULL))
    {
        g_strstrip(contents);
        if (*contents)
            portal->restore_token = contents;
        else
            g_free(contents);
    }
}

static void save_restore_token(struct portal *portal, const char *token)
{
    int fd;

    if (!portal->token_path || !token || !*token)
        return;
    fd = open(portal->token_path, O_WRONLY | O_CREAT | O_TRUNC, 0600);
    if (fd < 0)
        return;
    (void)!write(fd, token, strlen(token));
    close(fd);
}

static uint64_t now_ns(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000000000ull + ts.tv_nsec;
}

static int capture_init(void)
{
    struct capture_header *header;

    capture.fd = open(CAPTURE_PATH, O_RDWR | O_CREAT | O_TRUNC, 0600);
    if (capture.fd < 0)
    {
        fprintf(stderr, "open %s: %s\n", CAPTURE_PATH, strerror(errno));
        return -1;
    }
    if (ftruncate(capture.fd, CAPTURE_SIZE) < 0)
    {
        fprintf(stderr, "ftruncate: %s\n", strerror(errno));
        close(capture.fd);
        capture.fd = -1;
        return -1;
    }

    capture.data = mmap(NULL, CAPTURE_SIZE, PROT_READ | PROT_WRITE, MAP_SHARED, capture.fd, 0);
    if (capture.data == MAP_FAILED)
    {
        fprintf(stderr, "mmap: %s\n", strerror(errno));
        close(capture.fd);
        capture.fd = -1;
        return -1;
    }

    header = capture.header = (struct capture_header *)capture.data;
    memset(header, 0, sizeof(*header));
    header->magic = CAPTURE_MAGIC;
    header->header_size = sizeof(*header);
    header->format = 0; /* BGRA */
    capture.capacity = CAPTURE_SIZE - sizeof(*header);
    return 0;
}

static void capture_publish(const uint8_t *pixels, uint32_t width, uint32_t height, uint32_t stride)
{
    struct capture_header *header = capture.header;
    uint32_t sequence;
    size_t size;

    if (!header || !pixels || !width || !height || stride < width * 4)
        return;

    size = (size_t)stride * height;
    if (size > capture.capacity)
    {
        fprintf(stderr, "frame too large: %zu > %zu\n", size, capture.capacity);
        return;
    }

    sequence = header->sequence;
    header->sequence = sequence + 1;
    __sync_synchronize();

    header->width = width;
    header->height = height;
    header->stride = stride;
    header->frame_size = (uint32_t)size;
    header->timestamp = now_ns();
    header->refresh_num = capture.refresh_num;
    header->refresh_den = capture.refresh_den;
    memcpy(header + 1, pixels, size);

    __sync_synchronize();
    header->sequence = sequence + 2;

    capture.width = width;
    capture.height = height;
    capture.stride = stride;
    capture.frames++;
    if (header->timestamp - capture.last_report > 5ull * 1000000000ull)
    {
        capture.last_report = header->timestamp;
        fprintf(stderr, "capture: %ux%u, %llu frames\n", width, height,
                (unsigned long long)capture.frames);
    }
}

static void on_response(GDBusConnection *connection, const char *sender, const char *path,
        const char *interface, const char *signal, GVariant *parameters, gpointer user_data)
{
    struct request_state *state = user_data;
    uint32_t response;
    GVariant *results;

    (void)connection; (void)sender; (void)path; (void)interface; (void)signal;
    if (state->done)
        return;
    g_variant_get(parameters, "(u@a{sv})", &response, &results);
    state->response = response;
    state->results = results;
    state->done = TRUE;
    g_main_loop_quit(state->loop);
}

static gboolean on_request_timeout(gpointer user_data)
{
    struct request_state *state = user_data;

    state->timed_out = TRUE;
    state->timeout_id = 0;
    g_main_loop_quit(state->loop);
    return G_SOURCE_REMOVE;
}

static char *request_path(const char *sender, const char *token)
{
    char *sanitized = g_strdup(sender);
    char *p;
    char *path;

    for (p = sanitized; *p; ++p)
    {
        if (*p == ':' || *p == '.')
            *p = '_';
    }
    if (sanitized[0] == '_')
        memmove(sanitized, sanitized + 1, strlen(sanitized));
    path = g_strdup_printf("/org/freedesktop/portal/desktop/request/%s/%s", sanitized, token);
    g_free(sanitized);
    return path;
}

static GVariant *portal_request(struct portal *portal, const char *interface, const char *method,
        GVariant *parameters, const char *token, GError **error)
{
    struct request_state state = {0};
    const char *sender = g_dbus_connection_get_unique_name(portal->connection);
    char *path = request_path(sender, token);
    GVariant *reply;
    guint subscription;

    state.loop = portal->loop;
    fprintf(stderr, "portal %s request path: %s\n", method, path);
    subscription = g_dbus_connection_signal_subscribe(portal->connection,
            "org.freedesktop.portal.Desktop", "org.freedesktop.portal.Request", "Response",
            NULL, NULL, G_DBUS_SIGNAL_FLAGS_NONE, on_response, &state, NULL);

    reply = g_dbus_connection_call_sync(portal->connection,
            "org.freedesktop.portal.Desktop", "/org/freedesktop/portal/desktop",
            interface, method, parameters, G_VARIANT_TYPE("(o)"),
            G_DBUS_CALL_FLAGS_NONE, REQUEST_TIMEOUT_SECONDS * 1000, NULL, error);
    if (!reply)
    {
        g_dbus_connection_signal_unsubscribe(portal->connection, subscription);
        g_free(path);
        return NULL;
    }
    {
        const char *reply_path;
        g_variant_get(reply, "(&o)", &reply_path);
        fprintf(stderr, "portal %s reply path: %s\n", method, reply_path);
    }

    if (!state.done)
    {
        state.timeout_id = g_timeout_add_seconds(REQUEST_TIMEOUT_SECONDS,
                on_request_timeout, &state);
        g_main_loop_run(state.loop);
        if (state.timeout_id)
            g_source_remove(state.timeout_id);
    }
    g_dbus_connection_signal_unsubscribe(portal->connection, subscription);
    g_variant_unref(reply);
    g_free(path);

    if (state.timed_out)
    {
        g_set_error(error, G_IO_ERROR, G_IO_ERROR_TIMED_OUT, "portal request timed out");
        return NULL;
    }
    if (!state.done)
    {
        g_set_error(error, G_IO_ERROR, G_IO_ERROR_FAILED, "portal request cancelled");
        return NULL;
    }

    if (state.response != 0)
    {
        g_set_error(error, G_IO_ERROR, G_IO_ERROR_FAILED,
                "portal request rejected with response %u", state.response);
        g_variant_unref(state.results);
        return NULL;
    }

    return state.results;
}

static int portal_open(struct portal *portal)
{
    GVariantBuilder options;
    GVariant *results;
    GError *error = NULL;
    char token[64];
    const char *session;

    portal->connection = g_bus_get_sync(G_BUS_TYPE_SESSION, NULL, &error);
    if (!portal->connection)
    {
        fprintf(stderr, "session bus: %s\n", error->message);
        g_error_free(error);
        return -1;
    }
    portal->loop = g_main_loop_new(NULL, FALSE);
    load_restore_token(portal);

    snprintf(token, sizeof(token), "create_%u", g_random_int());
    g_variant_builder_init(&options, G_VARIANT_TYPE_VARDICT);
    g_variant_builder_add(&options, "{sv}", "session_handle_token", g_variant_new_string("livehime_capture"));
    g_variant_builder_add(&options, "{sv}", "handle_token", g_variant_new_string(token));
    results = portal_request(portal, "org.freedesktop.portal.ScreenCast", "CreateSession",
            g_variant_new("(a{sv})", &options), token, &error);
    if (!results)
    {
        fprintf(stderr, "CreateSession: %s\n", error->message);
        g_error_free(error);
        return -1;
    }
    if (!g_variant_lookup(results, "session_handle", "&s", &session))
    {
        fprintf(stderr, "CreateSession returned no session handle\n");
        g_variant_unref(results);
        return -1;
    }
    portal->session_handle = g_strdup(session);
    g_variant_unref(results);
    fprintf(stderr, "portal session: %s\n", portal->session_handle);

    snprintf(token, sizeof(token), "select_%u", g_random_int());
    g_variant_builder_init(&options, G_VARIANT_TYPE_VARDICT);
    g_variant_builder_add(&options, "{sv}", "handle_token", g_variant_new_string(token));
    g_variant_builder_add(&options, "{sv}", "types", g_variant_new_uint32(1));
    g_variant_builder_add(&options, "{sv}", "multiple", g_variant_new_boolean(FALSE));
    g_variant_builder_add(&options, "{sv}", "cursor_mode", g_variant_new_uint32(1));
    g_variant_builder_add(&options, "{sv}", "persist_mode", g_variant_new_uint32(2));
    if (portal->restore_token && *portal->restore_token)
        g_variant_builder_add(&options, "{sv}", "restore_token", g_variant_new_string(portal->restore_token));
    results = portal_request(portal, "org.freedesktop.portal.ScreenCast", "SelectSources",
            g_variant_new("(oa{sv})", portal->session_handle, &options), token, &error);
    if (!results)
    {
        fprintf(stderr, "SelectSources: %s\n", error->message);
        g_error_free(error);
        return -1;
    }
    g_variant_unref(results);

    snprintf(token, sizeof(token), "start_%u", g_random_int());
    g_variant_builder_init(&options, G_VARIANT_TYPE_VARDICT);
    g_variant_builder_add(&options, "{sv}", "handle_token", g_variant_new_string(token));
    results = portal_request(portal, "org.freedesktop.portal.ScreenCast", "Start",
            g_variant_new("(osa{sv})", portal->session_handle, "", &options), token, &error);
    if (!results)
    {
        fprintf(stderr, "Start: %s\n", error->message);
        g_error_free(error);
        return -1;
    }

    {
        GVariant *streams = g_variant_lookup_value(results, "streams", G_VARIANT_TYPE("a(ua{sv})"));
        GVariant *properties = NULL;
        const char *restore_token = NULL;

        if (g_variant_lookup(results, "restore_token", "&s", &restore_token))
            save_restore_token(portal, restore_token);
        if (!streams || !g_variant_n_children(streams))
        {
            fprintf(stderr, "Start returned no streams\n");
            if (streams) g_variant_unref(streams);
            g_variant_unref(results);
            return -1;
        }
        g_variant_get_child(streams, 0, "(u@a{sv})", &portal->node_id, &properties);
        if (properties) g_variant_unref(properties);
        g_variant_unref(streams);
    }
    g_variant_unref(results);
    fprintf(stderr, "portal stream node: %u\n", portal->node_id);

    {
        GUnixFDList *fd_list = NULL;
        GVariant *reply;
        gint32 fd_index;
        g_variant_builder_init(&options, G_VARIANT_TYPE_VARDICT);
        reply = g_dbus_connection_call_with_unix_fd_list_sync(portal->connection,
                "org.freedesktop.portal.Desktop", "/org/freedesktop/portal/desktop",
                "org.freedesktop.portal.ScreenCast", "OpenPipeWireRemote",
                g_variant_new("(oa{sv})", portal->session_handle, &options),
                G_VARIANT_TYPE("(h)"), G_DBUS_CALL_FLAGS_NONE, 30000,
                NULL, &fd_list, NULL, &error);
        if (!reply)
        {
            fprintf(stderr, "OpenPipeWireRemote: %s\n", error->message);
            g_error_free(error);
            return -1;
        }
        g_variant_get(reply, "(h)", &fd_index);
        portal->pipewire_fd = g_unix_fd_list_get(fd_list, fd_index, &error);
        g_variant_unref(reply);
        g_object_unref(fd_list);
        if (portal->pipewire_fd < 0)
        {
            fprintf(stderr, "portal fd: %s\n", error->message);
            g_error_free(error);
            return -1;
        }
    }

    return 0;
}

static void on_stream_state_changed(void *data, enum pw_stream_state old, enum pw_stream_state state,
        const char *error)
{
    (void)data; (void)old;
    fprintf(stderr, "pipewire state: %s%s%s\n", pw_stream_state_as_string(state),
            error ? ": " : "", error ? error : "");
    if (state == PW_STREAM_STATE_ERROR)
        running = 0;
}

static void on_stream_param_changed(void *data, uint32_t id, const struct spa_pod *param)
{
    struct spa_video_info info;
    (void)data;
    if (id != SPA_PARAM_Format || !param)
        return;
    if (spa_format_video_parse(param, &info) < 0)
        return;
    if (info.media_subtype != SPA_MEDIA_SUBTYPE_raw)
        return;
    capture.width = info.info.raw.size.width;
    capture.height = info.info.raw.size.height;
    capture.stride = capture.width * 4;
    if (info.info.raw.framerate.num && info.info.raw.framerate.denom)
    {
        capture.refresh_num = info.info.raw.framerate.num;
        capture.refresh_den = info.info.raw.framerate.denom;
    }
    else if (info.info.raw.max_framerate.num && info.info.raw.max_framerate.denom)
    {
        capture.refresh_num = info.info.raw.max_framerate.num;
        capture.refresh_den = info.info.raw.max_framerate.denom;
    }
    fprintf(stderr, "format: %dx%d @ %u/%u, spa format %u, stride unknown\n",
            info.info.raw.size.width, info.info.raw.size.height,
            capture.refresh_num, capture.refresh_den, info.info.raw.format);
}

static void on_stream_process(void *data)
{
    struct pw_stream *stream = data;
    struct pw_buffer *buffer;
    struct spa_buffer *spa_buffer;
    struct spa_data *spa_data;
    uint8_t *pixels;
    int32_t stride;
    uint32_t width, height;

    if (!(buffer = pw_stream_dequeue_buffer(stream)))
        return;
    spa_buffer = buffer->buffer;
    spa_data = &spa_buffer->datas[0];
    if (!spa_data->data || !spa_data->chunk)
    {
        pw_stream_queue_buffer(stream, buffer);
        return;
    }

    width = capture.width;
    height = capture.height;
    stride = spa_data->chunk->stride;
    pixels = (uint8_t *)spa_data->data + spa_data->chunk->offset;
    if (!width || !height || stride < (int32_t)width * 4)
    {
        pw_stream_queue_buffer(stream, buffer);
        return;
    }

    capture_publish(pixels, width, height, (uint32_t)stride);
    pw_stream_queue_buffer(stream, buffer);
}

static int pipewire_open(struct portal *portal)
{
    struct pw_thread_loop *loop;
    struct pw_context *context;
    struct pw_core *core;
    struct pw_stream *stream;
    struct spa_pod_builder builder;
    const struct spa_pod *params[2];
    uint8_t buffer[2048];
    struct spa_rectangle size = SPA_RECTANGLE(0, 0);
    int res;

    pw_init(NULL, NULL);
    loop = pw_thread_loop_new("livehime-capture", NULL);
    if (!loop)
        return -1;
    context = pw_context_new(pw_thread_loop_get_loop(loop), NULL, 0);
    if (!context)
        return -1;
    if (pw_thread_loop_start(loop) < 0)
        return -1;

    pw_thread_loop_lock(loop);
    core = pw_context_connect_fd(context, portal->pipewire_fd, NULL, 0);
    if (!core)
    {
        pw_thread_loop_unlock(loop);
        fprintf(stderr, "pw_context_connect_fd failed\n");
        return -1;
    }
    portal->pipewire_fd = -1;

    stream = pw_stream_new(core, "livehime-capture", NULL);
    if (!stream)
    {
        pw_thread_loop_unlock(loop);
        return -1;
    }
    portal->stream_events.version = PW_VERSION_STREAM_EVENTS;
    portal->stream_events.state_changed = on_stream_state_changed;
    portal->stream_events.param_changed = on_stream_param_changed;
    portal->stream_events.process = on_stream_process;
    pw_stream_add_listener(stream, &portal->stream_listener, &portal->stream_events, stream);

    spa_pod_builder_init(&builder, buffer, sizeof(buffer));
    params[0] = spa_pod_builder_add_object(&builder,
            SPA_TYPE_OBJECT_Format, SPA_PARAM_EnumFormat,
            SPA_FORMAT_mediaType, SPA_POD_Id(SPA_MEDIA_TYPE_video),
            SPA_FORMAT_mediaSubtype, SPA_POD_Id(SPA_MEDIA_SUBTYPE_raw),
            SPA_FORMAT_VIDEO_format, SPA_POD_CHOICE_ENUM_Id(4,
                    SPA_VIDEO_FORMAT_BGRA, SPA_VIDEO_FORMAT_BGRx,
                    SPA_VIDEO_FORMAT_RGBA, SPA_VIDEO_FORMAT_RGBx),
            SPA_FORMAT_VIDEO_size, SPA_POD_CHOICE_RANGE_Rectangle(&size,
                    &SPA_RECTANGLE(1, 1), &SPA_RECTANGLE(8192, 8192)),
            SPA_FORMAT_VIDEO_framerate, SPA_POD_CHOICE_RANGE_Fraction(&SPA_FRACTION(0, 1),
                    &SPA_FRACTION(0, 1), &SPA_FRACTION(240, 1)));
    params[1] = spa_pod_builder_add_object(&builder,
            SPA_TYPE_OBJECT_ParamBuffers, SPA_PARAM_Buffers,
            SPA_PARAM_BUFFERS_buffers, SPA_POD_CHOICE_RANGE_Int(4, 2, 8),
            SPA_PARAM_BUFFERS_blocks, SPA_POD_Int(1),
            SPA_PARAM_BUFFERS_dataType, SPA_POD_Int((1u << SPA_DATA_MemPtr) | (1u << SPA_DATA_MemFd)));

    res = pw_stream_connect(stream, PW_DIRECTION_INPUT, portal->node_id,
            PW_STREAM_FLAG_AUTOCONNECT | PW_STREAM_FLAG_MAP_BUFFERS, params, 2);
    pw_thread_loop_unlock(loop);
    if (res < 0)
    {
        fprintf(stderr, "pw_stream_connect: %s\n", strerror(-res));
        return -1;
    }
    fprintf(stderr, "pipewire stream connected\n");
    return 0;
}

int main(int argc, char **argv)
{
    struct portal portal = {0};
    const char *follow_env;
    const char *exit_log_path = NULL;
    int follow, seen = 0;
    int app_exited = 0;
    time_t deadline = 0, missing_since = 0;
    time_t exited_at = 0;
    int lock_status;
    (void)argc; (void)argv;

    signal(SIGINT, on_signal);
    signal(SIGTERM, on_signal);
    setvbuf(stderr, NULL, _IOLBF, 0);

    follow_env = getenv("LIVEHIME_CAPTURE_FOLLOW");
    follow = follow_env && strcmp(follow_env, "1") == 0;
    if (follow)
    {
        exit_log_path = getenv("LIVEHIME_CAPTURE_EXIT_LOG");
        fprintf(stderr, "following the livehime process\n");
        deadline = time(NULL) + FOLLOW_STARTUP_SECONDS;
    }

    lock_status = capture_lock();
    if (lock_status <= 0)
        return lock_status == 0 ? 0 : 1;

    if (capture_init() < 0)
        return 1;
    if (portal_open(&portal) < 0)
        return 1;
    if (pipewire_open(&portal) < 0)
        return 1;

    while (running)
    {
        if (follow)
        {
            if (exit_log_fd < 0 && exit_log_path && *exit_log_path)
            {
                if (exit_log_open(exit_log_path) == 0)
                    fprintf(stderr, "following application log %s\n", exit_log_path);
            }
            if (!app_exited && exit_log_seen())
            {
                app_exited = 1;
                exited_at = time(NULL);
                fprintf(stderr, "livehime reported application exit\n");
            }
            if (app_exited)
            {
                if (time(NULL) - exited_at >= EXIT_GRACE_SECONDS)
                {
                    pid_t lingering[16];
                    int count = livehime_collect(lingering, 16, 1);
                    int index;

                    for (index = 0; index < count; index++)
                        kill(lingering[index], SIGTERM);
                    if (count > 0)
                        fprintf(stderr, "terminated %d process(es) left by the application\n", count);
                    break;
                }
            }
            else if (livehime_running())
            {
                seen = 1;
                missing_since = 0;
            }
            else if (!seen)
            {
                if (time(NULL) >= deadline)
                {
                    fprintf(stderr, "livehime did not start, stopping capture\n");
                    break;
                }
            }
            else if (!missing_since)
            {
                missing_since = time(NULL);
            }
            else if (time(NULL) - missing_since >= FOLLOW_GRACE_SECONDS)
            {
                fprintf(stderr, "livehime exited, stopping capture\n");
                break;
            }
        }
        sleep(1);
    }

    fprintf(stderr, "captured %llu frames\n", (unsigned long long)capture.frames);
    if (exit_log_fd >= 0)
        close(exit_log_fd);
    if (capture.header)
    {
        capture.header->magic = 0;
        munmap(capture.data, CAPTURE_SIZE);
    }
    if (capture.fd >= 0)
        close(capture.fd);
    if (lock_fd >= 0)
        close(lock_fd);
    return 0;
}
