#pragma once

#include <QProcessEnvironment>
#include <QProcess>
#if defined(Q_OS_LINUX) && defined(TATER_TUBE_HANDHELD)
#include <QDir>
#include <QFileInfo>
#include <QList>
#include <sys/ioctl.h>
#include <libdrm/drm.h>
#include "DrmDisplayState.h"
#endif

namespace RuntimePlatform {

// Software-rendered DRM panels still hold a DRM master FD. Lend that ownership
// to external SDL players/games and reclaim it when their process exits.
inline void displayOwnership(bool release)
{
#if defined(Q_OS_LINUX) && defined(TATER_TUBE_HANDHELD)
    struct ReleasedDisplay { int fd; QList<DrmDisplay::Crtc> crtcs; };
    static QList<ReleasedDisplay> released;
    if (qEnvironmentVariableIntValue("TATER_TUBE_DRM_HANDOFF") != 1) return;
    if (release) {
        if (!released.isEmpty()) return;
        const QDir descriptors(QStringLiteral("/proc/self/fd"));
        for (const QString &name : descriptors.entryList(QDir::Files | QDir::System | QDir::NoDotAndDotDot)) {
            bool valid = false;
            const int fd = name.toInt(&valid);
            const QString target = QFileInfo(descriptors.filePath(name)).symLinkTarget();
            if (!valid || !target.startsWith(QStringLiteral("/dev/dri/card"))) continue;
            auto crtcs = DrmDisplay::capture(fd);
            if (!crtcs.isEmpty() && ::ioctl(fd, DRM_IOCTL_DROP_MASTER, 0) == 0)
                released.append({fd, crtcs});
        }
    } else {
        for (const auto &display : released) {
            const QString target = QFileInfo(QStringLiteral("/proc/self/fd/%1").arg(display.fd)).symLinkTarget();
            if (!target.startsWith(QStringLiteral("/dev/dri/card"))) continue;
            if (::ioctl(display.fd, DRM_IOCTL_SET_MASTER, 0) < 0)
                qWarning("[display] Could not reclaim the native DRM display");
            else if (!DrmDisplay::restore(display.fd, display.crtcs))
                qWarning("[display] Could not restore the native DRM display mode");
        }
        released.clear();
    }
#else
    Q_UNUSED(release);
#endif
}

inline constexpr bool steamBuild()
{
#ifdef TATER_TUBE_STEAM_BUILD
    return true;
#else
    return false;
#endif
}

inline constexpr bool handheldBuild()
{
#ifdef TATER_TUBE_HANDHELD
    return true;
#else
    return false;
#endif
}

inline void prepareDetachedHelper(QProcess &process)
{
#if defined(Q_OS_LINUX) && defined(TATER_TUBE_HANDHELD)
    // Qt 6.8's detached vfork path can initialize the forkfd fallback in
    // shared memory on old kernels, leaving the parent's SIGCHLD handler
    // uninstalled. A modifier selects regular fork before that double fork.
    process.setChildProcessModifier([] {});
#else
    Q_UNUSED(process);
#endif
}

// Keep the Pi desktop's Xwayland workaround, but never remove the only display
// available to mpv. Handheld launchers opt into native Wayland even when the
// compositor also provides Xwayland.
inline QProcessEnvironment videoEnvironment(QProcessEnvironment env)
{
    if (!env.value(QStringLiteral("DISPLAY")).isEmpty()
            && env.value(QStringLiteral("MP240_MPV_NATIVE_WAYLAND")) != QStringLiteral("1"))
        env.remove(QStringLiteral("WAYLAND_DISPLAY"));
    return env;
}

// The muOS launcher opts into its native SDL framebuffer player. This must not
// take the Pi's KMS/VT path, or a handheld's Wayland/desktop path.
inline bool framebufferVideo(const QProcessEnvironment &env)
{
    return env.value(QStringLiteral("MP240_MPV_FRAMEBUFFER")) == QStringLiteral("1")
        && env.value(QStringLiteral("QT_QPA_PLATFORM")).section(':', 0, 0)
            == QStringLiteral("linuxfb")
        && env.value(QStringLiteral("DISPLAY")).isEmpty()
        && env.value(QStringLiteral("WAYLAND_DISPLAY")).isEmpty();
}

inline bool routeGamepadThroughQml(bool hasWindow, bool windowActive,
                                 const QProcessEnvironment &env)
{
    const bool headless = env.value(QStringLiteral("DISPLAY")).isEmpty()
        && env.value(QStringLiteral("WAYLAND_DISPLAY")).isEmpty();
    return hasWindow && (headless || windowActive);
}

} // namespace RuntimePlatform
