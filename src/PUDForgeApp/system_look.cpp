// The system's accent color and color scheme (system_look.h). The Linux part is StarDraft's desktop portal reader
// (apps/common/desktop_xdg.cpp there): libdbus-1 loaded with dlopen when first needed, so the program builds without
// D-Bus headers and runs on a system without D-Bus (no portal then).

#include "system_look.h"

#if defined(_WIN32)
#include <windows.h>
#elif defined(__APPLE__)
#include <CoreFoundation/CoreFoundation.h>
#else
#include <dlfcn.h>

#include <cstdlib>
#include <cstring>
#include <ctime>
#include <filesystem>
#include <string>
#include <system_error>
#include <type_traits>
#endif

namespace pfapp {

#if defined(_WIN32)

bool systemAccentColor(uint8_t& r, uint8_t& g, uint8_t& b) {
    // DwmGetColorizationColor (dwmapi.dll, loaded here so the program needs no import of it): 0xAARRGGBB.
    using GetColor = HRESULT(WINAPI*)(DWORD*, BOOL*);
    static GetColor get = [] {
        HMODULE dwm = LoadLibraryW(L"dwmapi.dll");
        return dwm ? reinterpret_cast<GetColor>(reinterpret_cast<void*>(GetProcAddress(dwm, "DwmGetColorizationColor"))) : nullptr;
    }();
    DWORD c = 0;
    BOOL opaque = FALSE;
    if (!get || FAILED(get(&c, &opaque))) return false;
    r = uint8_t(c >> 16), g = uint8_t(c >> 8), b = uint8_t(c);
    return true;
}
int portalColorScheme() { return 0; }
void watchSystemLook() {}
bool systemLookChanged() { return false; }

#elif defined(__APPLE__)

bool systemAccentColor(uint8_t& r, uint8_t& g, uint8_t& b) {
    // AppleAccentColor: -1 graphite, 0 red, 1 orange, 2 yellow, 3 green, 4 blue (also: no value), 5 purple, 6 pink.
    // The colors are macOS's own (NSColor.systemXColor in the dark appearance).
    static const uint8_t kColors[8][3] = {{152, 152, 157}, {255, 69, 58},  {255, 159, 10}, {255, 214, 10},
                                          {48, 209, 88},   {10, 132, 255}, {191, 90, 242}, {255, 55, 95}};
    int index = 4;
    CFPropertyListRef v = CFPreferencesCopyAppValue(CFSTR("AppleAccentColor"), kCFPreferencesAnyApplication);
    if (v) {
        int n = 4;
        if (CFGetTypeID(v) == CFNumberGetTypeID() && CFNumberGetValue(static_cast<CFNumberRef>(v), kCFNumberIntType, &n)) index = n;
        else if (CFGetTypeID(v) == CFStringGetTypeID()) index = int(CFStringGetIntValue(static_cast<CFStringRef>(v)));
        CFRelease(v);
    }
    if (index < -1 || index > 6) index = 4;
    const uint8_t* c = kColors[index + 1];
    r = c[0], g = c[1], b = c[2];
    return true;
}
int portalColorScheme() { return 0; }
void watchSystemLook() {}
bool systemLookChanged() { return false; }

#else

namespace {

namespace fs = std::filesystem;

struct DBusError {  // (its layout in dbus-errors.h)
    const char* name;
    const char* message;
    unsigned int dummy;
    void* padding;
};
struct DBusIter {  // DBusMessageIter: a block that libdbus fills (it is smaller than this)
    alignas(8) unsigned char data[128];
};
using Conn = void;
using Msg = void;

enum : int { kInvalid = 0, kString = 's', kUint32 = 'u', kVariant = 'v', kDouble = 'd', kStruct = 'r' };

struct DBus {
    bool loaded = false;
    void (*error_init)(DBusError*) = nullptr;
    void (*error_free)(DBusError*) = nullptr;
    unsigned (*error_is_set)(const DBusError*) = nullptr;
    Conn* (*bus_get_private)(int, DBusError*) = nullptr;
    void (*set_exit_on_disconnect)(Conn*, unsigned) = nullptr;
    void (*add_match)(Conn*, const char*, DBusError*) = nullptr;
    Msg* (*new_method_call)(const char*, const char*, const char*, const char*) = nullptr;
    unsigned (*append_args)(Msg*, int, ...) = nullptr;
    Msg* (*send_with_reply_and_block)(Conn*, Msg*, int, DBusError*) = nullptr;
    unsigned (*read_write)(Conn*, int) = nullptr;
    Msg* (*pop_message)(Conn*) = nullptr;
    unsigned (*is_signal)(Msg*, const char*, const char*) = nullptr;
    void (*unref)(Msg*) = nullptr;
    unsigned (*iter_init)(Msg*, DBusIter*) = nullptr;
    int (*iter_type)(DBusIter*) = nullptr;
    void (*iter_recurse)(DBusIter*, DBusIter*) = nullptr;
    void (*iter_get_basic)(DBusIter*, void*) = nullptr;
    unsigned (*iter_next)(DBusIter*) = nullptr;
};

DBus& dbus() {
    static DBus d;
    static bool tried = false;
    if (tried) return d;
    tried = true;
    void* lib = dlopen("libdbus-1.so.3", RTLD_NOW | RTLD_LOCAL);
    if (!lib) return d;
    bool all = true;
    auto get = [&](auto& fn, const char* name) {
        fn = reinterpret_cast<std::remove_reference_t<decltype(fn)>>(dlsym(lib, name));
        if (!fn) all = false;
    };
    get(d.error_init, "dbus_error_init"), get(d.error_free, "dbus_error_free"), get(d.error_is_set, "dbus_error_is_set");
    get(d.bus_get_private, "dbus_bus_get_private"), get(d.set_exit_on_disconnect, "dbus_connection_set_exit_on_disconnect");
    get(d.add_match, "dbus_bus_add_match"), get(d.new_method_call, "dbus_message_new_method_call");
    get(d.append_args, "dbus_message_append_args"), get(d.send_with_reply_and_block, "dbus_connection_send_with_reply_and_block");
    get(d.read_write, "dbus_connection_read_write"), get(d.pop_message, "dbus_connection_pop_message");
    get(d.is_signal, "dbus_message_is_signal"), get(d.unref, "dbus_message_unref");
    get(d.iter_init, "dbus_message_iter_init"), get(d.iter_type, "dbus_message_iter_get_arg_type");
    get(d.iter_recurse, "dbus_message_iter_recurse"), get(d.iter_get_basic, "dbus_message_iter_get_basic");
    get(d.iter_next, "dbus_message_iter_next");
    d.loaded = all;
    return d;
}

// The session bus: a connection of this program's own (SDL has its own). None when there is no session bus (libdbus
// would start a bus of its own then: that is not wanted).
Conn* session() {
    static Conn* conn = nullptr;
    static bool tried = false;
    if (tried) return conn;
    tried = true;
    DBus& d = dbus();
    if (!d.loaded) return nullptr;
    const char* addr = std::getenv("DBUS_SESSION_BUS_ADDRESS");
    if (!addr || !*addr) {
        const char* run = std::getenv("XDG_RUNTIME_DIR");
        std::error_code ec;
        if (!run || !*run || !fs::exists(fs::path(run) / "bus", ec)) return nullptr;
    }
    DBusError err;
    d.error_init(&err);
    conn = d.bus_get_private(0, &err);  // (DBUS_BUS_SESSION)
    if (d.error_is_set(&err)) d.error_free(&err);
    if (conn) d.set_exit_on_disconnect(conn, 0);
    return conn;
}

// The portal reads run on the UI thread: each waits at most kPortalWaitMs. After a read that got no reply (a portal
// that hangs while it starts), the reads stop for kPortalPauseS, so the window does not wait again and again.
constexpr int kPortalWaitMs = 250;
constexpr std::time_t kPortalPauseS = 10;
std::time_t gPortalPausedUntil = 0;

// The portal's setting (ReadOne, else the older Read): the reply's value with its variants opened, in `out` (which
// points into the reply: unref it after use). Null: no portal or no such setting.
Msg* readSetting(const char* ns, const char* key, DBusIter& out) {
    if (!session() || (gPortalPausedUntil != 0 && std::time(nullptr) < gPortalPausedUntil)) return nullptr;
    DBus& d = dbus();
    for (const char* method : {"ReadOne", "Read"}) {
        Msg* m = d.new_method_call("org.freedesktop.portal.Desktop", "/org/freedesktop/portal/desktop", "org.freedesktop.portal.Settings", method);
        if (!m) return nullptr;
        d.append_args(m, kString, &ns, kString, &key, kInvalid);
        DBusError err;
        d.error_init(&err);
        Msg* reply = d.send_with_reply_and_block(session(), m, kPortalWaitMs, &err);
        d.unref(m);
        std::string error;
        if (d.error_is_set(&err)) {
            if (err.name) error = err.name;
            d.error_free(&err);
        }
        if (!reply) {
            if (error == "org.freedesktop.DBus.Error.NoReply" || error == "org.freedesktop.DBus.Error.Timeout" ||
                error == "org.freedesktop.DBus.Error.TimedOut") {
                gPortalPausedUntil = std::time(nullptr) + kPortalPauseS;
                return nullptr;
            }
            if (error == "org.freedesktop.DBus.Error.UnknownMethod") continue;  // (an old portal: try Read)
            return nullptr;
        }
        DBusIter it;
        if (!d.iter_init(reply, &it)) {
            d.unref(reply);
            return nullptr;
        }
        while (d.iter_type(&it) == kVariant) {
            DBusIter inner;
            d.iter_recurse(&it, &inner);
            it = inner;
        }
        out = it;
        return reply;
    }
    return nullptr;
}

bool gWatching = false;

}  // namespace

int portalColorScheme() {
    DBusIter it;
    Msg* reply = readSetting("org.freedesktop.appearance", "color-scheme", it);
    if (!reply) return 0;
    uint32_t v = 0;
    DBus& d = dbus();
    if (d.iter_type(&it) == kUint32) d.iter_get_basic(&it, &v);
    d.unref(reply);
    return v == 1 || v == 2 ? int(v) : 0;
}

bool systemAccentColor(uint8_t& r, uint8_t& g, uint8_t& b) {
    DBusIter it;
    Msg* reply = readSetting("org.freedesktop.appearance", "accent-color", it);
    if (!reply) return false;
    DBus& d = dbus();
    double c[3] = {-1, -1, -1};
    if (d.iter_type(&it) == kStruct) {
        DBusIter s;
        d.iter_recurse(&it, &s);
        for (int i = 0; i < 3; ++i) {
            if (d.iter_type(&s) != kDouble) break;
            d.iter_get_basic(&s, &c[i]);
            if (!d.iter_next(&s)) break;
        }
    }
    d.unref(reply);
    for (double v : c)
        if (v < 0 || v > 1) return false;  // (out of range: the user set no accent color)
    r = uint8_t(c[0] * 255 + 0.5), g = uint8_t(c[1] * 255 + 0.5), b = uint8_t(c[2] * 255 + 0.5);
    return true;
}

void watchSystemLook() {
    if (gWatching) return;
    Conn* c = session();
    if (!c) return;
    DBus& d = dbus();
    DBusError err;
    d.error_init(&err);
    d.add_match(c, "type='signal',interface='org.freedesktop.portal.Settings',member='SettingChanged'", &err);
    if (d.error_is_set(&err)) return d.error_free(&err);
    gWatching = true;
}

bool systemLookChanged() {
    if (!gWatching) return false;
    Conn* c = session();
    DBus& d = dbus();
    bool changed = false;
    d.read_write(c, 0);  // (reads what came; does not wait)
    while (Msg* m = d.pop_message(c)) {
        if (d.is_signal(m, "org.freedesktop.portal.Settings", "SettingChanged")) {
            DBusIter it;
            const char* ns = nullptr;
            if (d.iter_init(m, &it) && d.iter_type(&it) == kString) d.iter_get_basic(&it, &ns);
            if (ns && std::strcmp(ns, "org.freedesktop.appearance") == 0) changed = true;
        }
        d.unref(m);
    }
    return changed;
}

#endif

}  // namespace pfapp
