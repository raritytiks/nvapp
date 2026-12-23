#include "focus.h"

#include <cstdlib>
#include <cstring>
#include <ctime>
#include <dlfcn.h>
#include <unistd.h>

// The libraries are opened at run time. The driver has loaded them already if the
// game has a window of that kind, and the layer must not add any to other games.
// Only the few declarations used here are repeated.

namespace {

template <typename T>
bool load(void *library, T &function, const char *name)
{
    function = reinterpret_cast<T>(dlsym(library, name));
    return function;
}

uint64_t milliseconds()
{
    timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return uint64_t(ts.tv_sec) * 1000 + uint64_t(ts.tv_nsec) / 1'000'000;
}

// ---------------------------------------------------------------------------
// X11 and XWayland. That is nearly every game: Wine uses it too.

struct Connection;
struct Cookie { unsigned sequence; };
struct GenericError;
struct PropertyReply {
    uint8_t type, format;
    uint16_t sequence;
    uint32_t length, valueType, bytesAfter, valueLength;
    uint8_t pad[12];
    uint32_t value[1];
};
struct TreeReply {
    uint8_t type, pad;
    uint16_t sequence;
    uint32_t length, root, parent;
};
struct AtomReply {
    uint8_t type, pad;
    uint16_t sequence;
    uint32_t length, atom;
};

struct Xcb {
    Connection *(*connect)(const char *, int *);
    int (*hasError)(Connection *);
    void (*disconnect)(Connection *);
    Cookie (*internAtom)(Connection *, uint8_t, uint16_t, const char *);
    AtomReply *(*internAtomReply)(Connection *, Cookie, GenericError **);
    Cookie (*getProperty)(Connection *, uint8_t, uint32_t, uint32_t, uint32_t, uint32_t, uint32_t);
    PropertyReply *(*getPropertyReply)(Connection *, Cookie, GenericError **);
    Cookie (*queryTree)(Connection *, uint32_t);
    TreeReply *(*queryTreeReply)(Connection *, Cookie, GenericError **);

    static const Xcb *get()
    {
        static Xcb xcb;
        static const bool ok = [] {
            void *lib = dlopen("libxcb.so.1", RTLD_NOW | RTLD_LOCAL);
            return lib && load(lib, xcb.connect, "xcb_connect")
                   && load(lib, xcb.hasError, "xcb_connection_has_error")
                   && load(lib, xcb.disconnect, "xcb_disconnect")
                   && load(lib, xcb.internAtom, "xcb_intern_atom")
                   && load(lib, xcb.internAtomReply, "xcb_intern_atom_reply")
                   && load(lib, xcb.getProperty, "xcb_get_property")
                   && load(lib, xcb.getPropertyReply, "xcb_get_property_reply")
                   && load(lib, xcb.queryTree, "xcb_query_tree")
                   && load(lib, xcb.queryTreeReply, "xcb_query_tree_reply");
        }();
        return ok ? &xcb : nullptr;
    }
};

template <typename T>
struct Reply {
    T *data;
    explicit Reply(T *reply) : data(reply) { }
    ~Reply() { free(data); }
    Reply(const Reply &) = delete;
    explicit operator bool() const { return data; }
    T *operator->() const { return data; }
};

class X11Focus final : public Focus {
public:
    X11Focus(const Xcb *xcb, uint32_t window) : m_xcb(xcb), m_window(window)
    {
        m_connection = m_xcb->connect(nullptr, nullptr);
        m_active = atom("_NET_ACTIVE_WINDOW");
        m_pid = atom("_NET_WM_PID");
    }
    ~X11Focus() override { m_xcb->disconnect(m_connection); }

    bool focused() override
    {
        // In the background a frame takes long anyway, and coming back should be quick
        const uint64_t now = milliseconds();
        if (m_focused && now - m_checked < 250)
            return true;
        m_checked = now;
        m_focused = check();
        return m_focused;
    }

private:
    bool check()
    {
        if (!m_active || m_xcb->hasError(m_connection))
            return true;
        // The chain up to the root: a window manager or Wine may have put the
        // window of the game into another one.
        uint32_t chain[16], count = 0, root = 0;
        for (uint32_t window = m_window; window && window != root && count < 16;) {
            const Reply tree(m_xcb->queryTreeReply(
                m_connection, m_xcb->queryTree(m_connection, window), nullptr));
            if (!tree)
                break;
            chain[count++] = window;
            root = tree->root;
            window = tree->parent;
        }
        if (!root)
            return true; // the window is gone
        uint32_t active = 0;
        if (!number(root, m_active, &active))
            return true; // no window manager that tells
        for (uint32_t i = 0; i < count; ++i) {
            if (chain[i] == active)
                return true;
        }
        // Wine can draw into a window that is not below the visible one
        uint32_t pid = 0;
        return active && m_pid && number(active, m_pid, &pid) && pid == uint32_t(getpid());
    }

    uint32_t atom(const char *name)
    {
        const Reply reply(m_xcb->internAtomReply(
            m_connection, m_xcb->internAtom(m_connection, 1, uint16_t(strlen(name)), name), nullptr));
        return reply ? reply->atom : 0;
    }
    bool number(uint32_t window, uint32_t property, uint32_t *value)
    {
        const Reply reply(m_xcb->getPropertyReply(
            m_connection, m_xcb->getProperty(m_connection, 0, window, property, 0, 0, 1), nullptr));
        if (!reply || reply->format != 32 || reply->valueLength < 1)
            return false;
        *value = reply->value[0];
        return true;
    }

    const Xcb *const m_xcb;
    const uint32_t m_window;
    Connection *m_connection;
    uint32_t m_active = 0, m_pid = 0;
    uint64_t m_checked = 0;
    bool m_focused = true;
};

// ---------------------------------------------------------------------------
// Wayland: the window with the keyboard. The objects live on the connection of
// the game, but in a queue of their own, so the game does not see them.

struct Proxy;
struct Queue;
struct Interface { const char *name; };
using Listener = void (*)();

struct Wayland {
    Queue *(*createQueue)(wl_display *);
    void (*destroyQueue)(Queue *);
    int (*dispatchPending)(wl_display *, Queue *);
    int (*flush)(wl_display *);
    void *(*createWrapper)(void *);
    void (*destroyWrapper)(void *);
    void (*setQueue)(Proxy *, Queue *);
    Proxy *(*construct)(Proxy *, uint32_t, const Interface *, uint32_t, ...);
    void (*marshal)(Proxy *, uint32_t, ...);
    int (*addListener)(Proxy *, const Listener *, void *);
    void (*destroy)(Proxy *);
    uint32_t (*version)(Proxy *);
    const Interface *registry, *seat, *keyboard;

    static const Wayland *get()
    {
        static Wayland wl;
        static const bool ok = [] {
            void *lib = dlopen("libwayland-client.so.0", RTLD_NOW | RTLD_LOCAL);
            return lib && load(lib, wl.createQueue, "wl_display_create_queue")
                   && load(lib, wl.destroyQueue, "wl_event_queue_destroy")
                   && load(lib, wl.dispatchPending, "wl_display_dispatch_queue_pending")
                   && load(lib, wl.flush, "wl_display_flush")
                   && load(lib, wl.createWrapper, "wl_proxy_create_wrapper")
                   && load(lib, wl.destroyWrapper, "wl_proxy_wrapper_destroy")
                   && load(lib, wl.setQueue, "wl_proxy_set_queue")
                   && load(lib, wl.construct, "wl_proxy_marshal_constructor_versioned")
                   && load(lib, wl.marshal, "wl_proxy_marshal")
                   && load(lib, wl.addListener, "wl_proxy_add_listener")
                   && load(lib, wl.destroy, "wl_proxy_destroy")
                   && load(lib, wl.version, "wl_proxy_get_version")
                   && load(lib, wl.registry, "wl_registry_interface")
                   && load(lib, wl.seat, "wl_seat_interface")
                   && load(lib, wl.keyboard, "wl_keyboard_interface");
        }();
        return ok ? &wl : nullptr;
    }
};

class WaylandFocus final : public Focus {
public:
    WaylandFocus(const Wayland *wl, wl_display *display) : m_wl(wl), m_display(display)
    {
        m_queue = m_wl->createQueue(display);
        auto *const wrapper = static_cast<Proxy *>(m_wl->createWrapper(display));
        if (!m_queue || !wrapper)
            return;
        m_wl->setQueue(wrapper, m_queue);
        constexpr uint32_t kGetRegistry = 1;
        m_registry = m_wl->construct(wrapper, kGetRegistry, m_wl->registry, 1, nullptr);
        m_wl->destroyWrapper(wrapper);
        if (m_registry)
            m_wl->addListener(m_registry, kRegistry, this);
        m_wl->flush(display);
    }
    ~WaylandFocus() override
    {
        constexpr uint32_t kReleaseKeyboard = 0, kReleaseSeat = 3;
        if (m_keyboard) {
            if (m_wl->version(m_keyboard) >= 3)
                m_wl->marshal(m_keyboard, kReleaseKeyboard);
            m_wl->destroy(m_keyboard);
        }
        if (m_seat) {
            if (m_wl->version(m_seat) >= 5)
                m_wl->marshal(m_seat, kReleaseSeat);
            m_wl->destroy(m_seat);
        }
        if (m_registry)
            m_wl->destroy(m_registry);
        if (m_queue)
            m_wl->destroyQueue(m_queue);
        m_wl->flush(m_display);
    }

    bool focused() override
    {
        // Only handles what the game or the driver has read, never waits
        if (m_queue)
            m_wl->dispatchPending(m_display, m_queue);
        return m_focused || !m_known;
    }

private:
    static WaylandFocus *self(void *data) { return static_cast<WaylandFocus *>(data); }

    static void global(void *data, Proxy *registry, uint32_t name, const char *interface, uint32_t version)
    {
        WaylandFocus *const f = self(data);
        if (f->m_seat || strcmp(interface, "wl_seat") != 0)
            return;
        constexpr uint32_t kBind = 0;
        const uint32_t used = version < 5 ? version : 5;
        f->m_seat = f->m_wl->construct(registry, kBind, f->m_wl->seat, used, name, interface, used, nullptr);
        if (f->m_seat)
            f->m_wl->addListener(f->m_seat, kSeat, f);
        f->m_wl->flush(f->m_display);
    }
    static void globalRemove(void *, Proxy *, uint32_t) { }

    static void capabilities(void *data, Proxy *seat, uint32_t capabilities)
    {
        WaylandFocus *const f = self(data);
        constexpr uint32_t kHasKeyboard = 2, kGetKeyboard = 1;
        if (f->m_keyboard || !(capabilities & kHasKeyboard))
            return;
        f->m_keyboard = f->m_wl->construct(seat, kGetKeyboard, f->m_wl->keyboard, f->m_wl->version(seat), nullptr);
        if (f->m_keyboard)
            f->m_wl->addListener(f->m_keyboard, kKeyboard, f);
        f->m_wl->flush(f->m_display);
    }
    static void seatName(void *, Proxy *, const char *) { }

    static void keymap(void *, Proxy *, uint32_t, int32_t fd, uint32_t) { close(fd); }
    // The connection belongs to this program, so any window counts: it may draw
    // into a part of the window that never gets the keyboard itself.
    static void enter(void *data, Proxy *, uint32_t, void *, void *)
    {
        self(data)->m_focused = self(data)->m_known = true;
    }
    static void leave(void *data, Proxy *, uint32_t, void *) { self(data)->m_focused = false; }
    static void key(void *, Proxy *, uint32_t, uint32_t, uint32_t, uint32_t) { }
    static void modifiers(void *, Proxy *, uint32_t, uint32_t, uint32_t, uint32_t, uint32_t) { }
    static void repeatInfo(void *, Proxy *, int32_t, int32_t) { }

    static const Listener kRegistry[2], kSeat[2], kKeyboard[6];

    const Wayland *const m_wl;
    wl_display *const m_display;
    Queue *m_queue = nullptr;
    Proxy *m_registry = nullptr, *m_seat = nullptr, *m_keyboard = nullptr;
    bool m_focused = false;
    bool m_known = false; // it had the keyboard once
};

#define EVENT(function) reinterpret_cast<Listener>(function)
const Listener WaylandFocus::kRegistry[] = {EVENT(global), EVENT(globalRemove)};
const Listener WaylandFocus::kSeat[] = {EVENT(capabilities), EVENT(seatName)};
const Listener WaylandFocus::kKeyboard[] = {EVENT(keymap), EVENT(enter), EVENT(leave),
                                            EVENT(key), EVENT(modifiers), EVENT(repeatInfo)};
#undef EVENT

} // namespace

std::unique_ptr<Focus> Focus::x11(uint32_t window)
{
    const Xcb *const xcb = Xcb::get();
    return xcb ? std::make_unique<X11Focus>(xcb, window) : nullptr;
}

std::unique_ptr<Focus> Focus::wayland(wl_display *display)
{
    const Wayland *const wl = Wayland::get();
    return wl ? std::make_unique<WaylandFocus>(wl, display) : nullptr;
}
