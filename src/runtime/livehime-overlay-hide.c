/*
 * livehime-overlay-hide - unmap the overlay toplevels Wine creates for
 * Livehime's layered child windows.
 *
 * Livehime builds its OBS preview canvas as a WS_EX_LAYERED child window
 * (class "ViewsNativeControlContainer") and then paints the preview into the
 * parent window.  Wine gives every layered child its own X11 toplevel: it is
 * override-redirect, it is transient for the Livehime window, it follows that
 * window around, and it always stays above it.  Nothing ever draws into that
 * surface, so it shows up as an opaque black rectangle of exactly the preview
 * canvas size that covers the preview.  A compositor cannot restack
 * override-redirect windows, and the application never sees the X window, so
 * unmapping the toplevel is the only fix that leaves both sides alone.
 *
 * Overlays are recognised by shape: override-redirect, Livehime's WM_CLASS,
 * WM_TRANSIENT_FOR set, and exactly one child window that is not
 * override-redirect and has the same size as its parent.  Popup menus and
 * tooltips own no such child, so they are left visible.
 *
 * The program watches the display until Livehime is gone.
 */

#define _POSIX_C_SOURCE 200809L

#include <dirent.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/file.h>
#include <sys/select.h>
#include <time.h>
#include <unistd.h>

#include <X11/Xlib.h>
#include <X11/Xutil.h>

#define APP_CLASS "livehime.exe"
#define APP_EXIT_GRACE 3
#define STARTUP_GRACE 300
#define TICK_MS 500
#define RESCAN_TICKS 4

static int ignore_xerror(Display *display, XErrorEvent *event)
{
    (void)display;
    (void)event;
    return 0;
}

static int is_app_process_name(const char *name)
{
    const char *base;
    char lower[64];
    size_t length, i;

    base = strrchr(name, '\\');
    if (base)
        base++;
    else
        base = name;
    name = strrchr(base, '/');
    if (name)
        base = name + 1;

    length = strlen(base);
    if (length == 0 || length >= sizeof(lower))
        return 0;
    for (i = 0; i < length; i++)
        lower[i] = (base[i] >= 'A' && base[i] <= 'Z') ? base[i] + ('a' - 'A') : base[i];
    lower[length] = '\0';
    return strcmp(lower, APP_CLASS) == 0;
}

static int app_running(void)
{
    DIR *proc;
    struct dirent *entry;
    int found = 0;

    proc = opendir("/proc");
    if (!proc)
        return 0;

    while (!found && (entry = readdir(proc)) != NULL) {
        char path[300], cmdline[512];
        int fd;
        ssize_t got;

        if (entry->d_name[0] < '0' || entry->d_name[0] > '9')
            continue;
        snprintf(path, sizeof(path), "/proc/%s/cmdline", entry->d_name);
        fd = open(path, O_RDONLY);
        if (fd < 0)
            continue;
        got = read(fd, cmdline, sizeof(cmdline) - 1);
        close(fd);
        if (got <= 0)
            continue;
        cmdline[got] = '\0';
        found = is_app_process_name(cmdline);
    }
    closedir(proc);
    return found;
}

static int class_matches_app(Display *display, Window window, const XWindowAttributes *attributes)
{
    XClassHint hint = {0};
    int matches;

    if (!XGetClassHint(display, window, &hint))
        return 0;
    matches = hint.res_name && strcasecmp(hint.res_name, APP_CLASS) == 0;
    if (hint.res_name)
        XFree(hint.res_name);
    if (hint.res_class)
        XFree(hint.res_class);
    return matches && attributes->override_redirect;
}

/* The layered child's toplevel owns exactly one plain child of its own size. */
static int has_wrapped_child(Display *display, Window window, const XWindowAttributes *attributes)
{
    Window root, parent, *children = NULL;
    unsigned int count = 0;
    XWindowAttributes child_attributes;
    int wrapped;

    if (!XQueryTree(display, window, &root, &parent, &children, &count))
        return 0;
    wrapped = count == 1 && XGetWindowAttributes(display, children[0], &child_attributes)
        && !child_attributes.override_redirect
        && child_attributes.width == attributes->width
        && child_attributes.height == attributes->height;
    if (children)
        XFree(children);
    return wrapped;
}

static int hide_overlay(Display *display, Window window)
{
    XWindowAttributes attributes;
    Window for_window = 0;

    if (!XGetWindowAttributes(display, window, &attributes))
        return 0;
    if (attributes.override_redirect != True || attributes.map_state != IsViewable)
        return 0;
    if (!class_matches_app(display, window, &attributes))
        return 0;
    if (!XGetTransientForHint(display, window, &for_window) || for_window == None)
        return 0;
    if (!has_wrapped_child(display, window, &attributes))
        return 0;

    XUnmapWindow(display, window);
    XSync(display, False);
    fprintf(stderr, "livehime-overlay-hide: hid overlay 0x%lx %dx%d\n",
            window, attributes.width, attributes.height);
    return 1;
}

static void scan(Display *display, Window root)
{
    Window root_return, parent_return, *children = NULL;
    unsigned int count = 0, i;

    if (!XQueryTree(display, root, &root_return, &parent_return, &children, &count))
        return;
    for (i = 0; i < count; i++)
        hide_overlay(display, children[i]);
    if (children)
        XFree(children);
}

static int single_instance(void)
{
    static int fd = -1;
    const char *runtime = getenv("XDG_RUNTIME_DIR");
    char path[256];

    if (runtime && runtime[0])
        snprintf(path, sizeof(path), "%s/livehime-capture/overlay-hide.lock", runtime);
    else
        snprintf(path, sizeof(path), "/tmp/livehime-overlay-hide.lock");

    fd = open(path, O_CREAT | O_RDWR, 0600);
    if (fd < 0)
        return 1;
    if (flock(fd, LOCK_EX | LOCK_NB) < 0) {
        close(fd);
        return 0;
    }
    return 1;
}

int main(void)
{
    Display *display;
    Window root;
    time_t started, last_seen = 0;
    int seen_app = 0, ticks = 0;

    if (!single_instance())
        return 0;

    display = XOpenDisplay(NULL);
    if (!display) {
        fprintf(stderr, "livehime-overlay-hide: cannot open display %s\n",
                getenv("DISPLAY") ? getenv("DISPLAY") : "(unset)");
        return 1;
    }

    XSetErrorHandler(ignore_xerror);
    root = DefaultRootWindow(display);
    XSelectInput(display, root, SubstructureNotifyMask);

    started = time(NULL);
    scan(display, root);

    for (;;) {
        XEvent event;
        fd_set read_set;
        struct timeval timeout;
        time_t now;

        while (XPending(display)) {
            XNextEvent(display, &event);
            if (event.type == MapNotify)
                hide_overlay(display, event.xmap.window);
        }

        FD_ZERO(&read_set);
        FD_SET(ConnectionNumber(display), &read_set);
        timeout.tv_sec = 0;
        timeout.tv_usec = TICK_MS * 1000;
        select(ConnectionNumber(display) + 1, &read_set, NULL, NULL, &timeout);

        now = time(NULL);
        if (app_running()) {
            seen_app = 1;
            last_seen = now;
        } else if (seen_app && now - last_seen >= APP_EXIT_GRACE) {
            break;
        } else if (!seen_app && now - started >= STARTUP_GRACE) {
            break;
        }

        if (++ticks % RESCAN_TICKS == 0)
            scan(display, root);
    }

    XCloseDisplay(display);
    return 0;
}
