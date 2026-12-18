#include "globalshortcutmanager.h"

#include <QSettings>
#include <QApplication>
#include <QWidget>
#include <QMainWindow>
#include <QLineEdit>
#include <QPlainTextEdit>
#include <QKeySequenceEdit>
#include <QDebug>

#ifdef HAVE_X11
#include <QGuiApplication>

#include <X11/Xlib.h>
#include <X11/keysym.h>
#include <X11/XF86keysym.h>
#include <xcb/xcb.h>

static constexpr unsigned s_ignoredMasks[] = {
    0,
    Mod2Mask,
    LockMask,
    Mod5Mask,
    Mod2Mask | LockMask,
    Mod2Mask | Mod5Mask,
    LockMask | Mod5Mask,
    Mod2Mask | LockMask | Mod5Mask,
};
#endif // HAVE_X11

static const QList<ShortcutDef> s_defs = {
    { "play_pause",        "Play / Pause",           "Ctrl+P",     true  },
    { "next_track",        "Next Track",             "Ctrl+Right", true  },
    { "prev_track",        "Previous Track",         "Ctrl+Left",  true  },
    { "vol_up",            "Volume Up",              "Ctrl+Up",    true  },
    { "vol_down",          "Volume Down",            "Ctrl+Down",  true  },
    { "seek_fwd",          "Seek Forward 5s",        "Shift+Right",false },
    { "seek_back",         "Seek Back 5s",           "Shift+Left", false },
    { "open_settings",     "Open Settings",          "Ctrl+,",     false },
    { "invert_selection",  "Playlist: Invert Selection", "Ctrl+A", false },
    { "remove_selected",   "Playlist: Remove Selected",  "Delete", false },
    };

const QList<ShortcutDef> &GlobalShortcutManager::definitions()
{
    return s_defs;
}
QList<ShortcutBinding> GlobalShortcutManager::loadBindings()
{
    QSettings s("MusicPlayer", "musicplayer");
    QList<ShortcutBinding> result;
    int n = s.beginReadArray("shortcuts/bindings");
    if (n == 0) {
        s.endArray();
        // First run after upgrading — migrate the old one-key-per-action format.
        for (const ShortcutDef &def : s_defs) {
            ShortcutBinding b;
            b.id     = def.id;
            b.key    = s.value("shortcuts/" + def.id, def.defaultKey).toString();
            b.global = s.value("shortcuts/" + def.id + "_global", def.defaultGlobal).toBool();
            if (!b.key.isEmpty())
                result.append(b);
        }
        saveBindings(result);
        return result;
    }
    for (int i = 0; i < n; ++i) {
        s.setArrayIndex(i);
        ShortcutBinding b;
        b.id     = s.value("id").toString();
        b.key    = s.value("key").toString();
        b.global = s.value("global").toBool();
        result.append(b);
    }
    s.endArray();
    return result;
}

void GlobalShortcutManager::saveBindings(const QList<ShortcutBinding> &bindings)
{
    QSettings s("MusicPlayer", "musicplayer");
    s.beginWriteArray("shortcuts/bindings");
    for (int i = 0; i < bindings.size(); ++i) {
        s.setArrayIndex(i);
        s.setValue("id",     bindings[i].id);
        s.setValue("key",    bindings[i].key);
        s.setValue("global", bindings[i].global);
    }
    s.endArray();
}
// ── Conversion helpers ──────────────────────────────────────────────────────
#ifdef HAVE_X11

static unsigned qtModToX11(Qt::KeyboardModifiers m)
{
    unsigned x = 0;
    if (m & Qt::ShiftModifier)   x |= ShiftMask;
    if (m & Qt::ControlModifier) x |= ControlMask;
    if (m & Qt::AltModifier)     x |= Mod1Mask;
    if (m & Qt::MetaModifier)    x |= Mod4Mask;
    return x;
}

static KeySym qtKeyToKeySym(int k)
{
    if (k >= Qt::Key_A && k <= Qt::Key_Z) return k + 0x20;
    if (k >= Qt::Key_0 && k <= Qt::Key_9) return k;

    switch (k) {
    case Qt::Key_Space:         return XK_space;
    case Qt::Key_Return:        return XK_Return;
    case Qt::Key_Escape:        return XK_Escape;
    case Qt::Key_Tab:           return XK_Tab;
    case Qt::Key_Backspace:     return XK_BackSpace;
    case Qt::Key_Delete:        return XK_Delete;
    case Qt::Key_Home:          return XK_Home;
    case Qt::Key_End:           return XK_End;
    case Qt::Key_Left:          return XK_Left;
    case Qt::Key_Right:         return XK_Right;
    case Qt::Key_Up:            return XK_Up;
    case Qt::Key_Down:          return XK_Down;
    case Qt::Key_PageUp:        return XK_Page_Up;
    case Qt::Key_PageDown:      return XK_Page_Down;
    case Qt::Key_F1:            return XK_F1;
    case Qt::Key_F2:            return XK_F2;
    case Qt::Key_F3:            return XK_F3;
    case Qt::Key_F4:            return XK_F4;
    case Qt::Key_F5:            return XK_F5;
    case Qt::Key_F6:            return XK_F6;
    case Qt::Key_F7:            return XK_F7;
    case Qt::Key_F8:            return XK_F8;
    case Qt::Key_F9:            return XK_F9;
    case Qt::Key_F10:           return XK_F10;
    case Qt::Key_F11:           return XK_F11;
    case Qt::Key_F12:           return XK_F12;
    case Qt::Key_Comma:         return XK_comma;
    case Qt::Key_Period:        return XK_period;
    case Qt::Key_Slash:         return XK_slash;
    case Qt::Key_Semicolon:     return XK_semicolon;
    case Qt::Key_Minus:         return XK_minus;
    case Qt::Key_Equal:         return XK_equal;
    case Qt::Key_BracketLeft:   return XK_bracketleft;
    case Qt::Key_BracketRight:  return XK_bracketright;
    case Qt::Key_Backslash:     return XK_backslash;
    case Qt::Key_QuoteLeft:     return XK_grave;
    case Qt::Key_Apostrophe:    return XK_apostrophe;
    case Qt::Key_MediaPlay:     return XF86XK_AudioPlay;
    case Qt::Key_MediaStop:     return XF86XK_AudioStop;
    case Qt::Key_MediaNext:     return XF86XK_AudioNext;
    case Qt::Key_MediaPrevious: return XF86XK_AudioPrev;
    case Qt::Key_VolumeUp:      return XF86XK_AudioRaiseVolume;
    case Qt::Key_VolumeDown:    return XF86XK_AudioLowerVolume;
    default: return NoSymbol;
    }
}

static int x11ErrIgnore(Display *, XErrorEvent *) { return 0; }

// Qt6 dropped QX11Info; the display now comes from the platform interface.
// Null when running on Wayland / any non-xcb platform.
static Display *x11Display()
{
    if (auto *x11 = qGuiApp->nativeInterface<QNativeInterface::QX11Application>())
        return x11->display();
    return nullptr;
}

#endif // HAVE_X11

// ── Lifecycle ───────────────────────────────────────────────────────────────

GlobalShortcutManager::GlobalShortcutManager(QObject *parent)
    : QObject(parent)
{
    qApp->installNativeEventFilter(this);
    grabAll();
}

GlobalShortcutManager::~GlobalShortcutManager()
{
    ungrabAll();
    qApp->removeNativeEventFilter(this);
}

void GlobalShortcutManager::reload()
{
    ungrabAll();
    grabAll();
}

// ── Grab / ungrab ───────────────────────────────────────────────────────────

void GlobalShortcutManager::ungrabAll()
{
#ifdef HAVE_X11
    // Release X11 grabs
    if (!m_grabs.isEmpty()) {
        Display *disp = x11Display();
        if (disp) {
            Window root = DefaultRootWindow(disp);
            XSetErrorHandler(x11ErrIgnore);
            for (const Grab &g : m_grabs)
                for (unsigned ign : s_ignoredMasks)
                    XUngrabKey(disp, g.keycode, g.modifiers | ign, root);
            XFlush(disp);
            XSetErrorHandler(nullptr);
        }
        m_grabs.clear();
    }
#endif

    // Release local QShortcuts
    qDeleteAll(m_localShortcuts);
    m_localShortcuts.clear();
}

void GlobalShortcutManager::grabAll()
{
    QList<ShortcutBinding> bindings = loadBindings();

    QWidget *parentWidget = qobject_cast<QWidget *>(parent());

#ifdef HAVE_X11
    Display *disp = x11Display();
    Window   root = disp ? DefaultRootWindow(disp) : 0;
    if (disp)
        XSetErrorHandler(x11ErrIgnore);
    const bool canGrab = (disp != nullptr);
#else
    [[maybe_unused]] const bool canGrab = false;   // no OS-level grab backend on this platform
#endif

    for (const ShortcutBinding &b : bindings) {
        QKeySequence seq(b.key);
        if (seq.isEmpty()) continue;

#ifdef HAVE_X11
        if (b.global && canGrab) {
            int combined = seq[0].toCombined();
            auto mods  = Qt::KeyboardModifiers(combined & Qt::KeyboardModifierMask);
            int  qtKey = combined & ~Qt::KeyboardModifierMask;
            KeySym sym = qtKeyToKeySym(qtKey);
            if (sym == NoSymbol) {
                qWarning() << "GlobalShortcutManager: no keysym for" << b.key;
                continue;
            }
            int keycode = XKeysymToKeycode(disp, sym);
            if (keycode == 0) {
                qWarning() << "GlobalShortcutManager: no keycode for" << b.key;
                continue;
            }
            unsigned modMask = qtModToX11(mods);
            for (unsigned ign : s_ignoredMasks)
                XGrabKey(disp, keycode, modMask | ign, root,
                         False, GrabModeAsync, GrabModeAsync);
            m_grabs.append({ b.id, keycode, modMask });
            continue;
        }
#endif
        // Local (in-window) shortcut. Also the fallback for "global" bindings
        // when there is no grab backend (macOS, Wayland): they still work
        // while the window is focused instead of being dead.
        if (parentWidget) {
            auto *sc = new QShortcut(seq, parentWidget);
            connect(sc, &QShortcut::activated, this, [this, id = b.id]{
                emit activated(id);
            });
            m_localShortcuts.append(sc);
        }
    }
}

// ── Event filter ────────────────────────────────────────────────────────────

bool GlobalShortcutManager::nativeEventFilter(const QByteArray &eventType,
                                              void *message, qintptr *)
{
#ifndef HAVE_X11
    Q_UNUSED(eventType) Q_UNUSED(message)
    return false;
#else
    if (eventType != "xcb_generic_event_t") return false;

    auto *ev = static_cast<xcb_generic_event_t *>(message);
    if ((ev->response_type & ~0x80) != XCB_KEY_PRESS) return false;

    auto *kev = static_cast<xcb_key_press_event_t *>(message);
    unsigned cleanMods = kev->state & ~(Mod2Mask | LockMask | Mod5Mask);

    for (const Grab &g : m_grabs) {
        if (g.keycode != static_cast<int>(kev->detail) || g.modifiers != cleanMods)
            continue;

        // Don't fire while user is typing or rebinding
        QWidget *fw = QApplication::focusWidget();
        bool inTextInput = fw && (
                               qobject_cast<QLineEdit *>(fw)      ||
                               qobject_cast<QPlainTextEdit *>(fw) ||
                               qobject_cast<QKeySequenceEdit *>(fw)
                               );
        if (inTextInput) return false;

        emit activated(g.id);
        return true;
    }
    return false;
#endif // HAVE_X11
}
