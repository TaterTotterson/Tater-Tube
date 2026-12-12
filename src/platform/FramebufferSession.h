#pragma once

#include <QGuiApplication>
#include <QPointer>
#include <QVector>
#include <QWindow>
#include <QDebug>
#include "RuntimePlatform.h"

#ifdef Q_OS_LINUX
#include <fcntl.h>
#include <linux/fb.h>
#include <sys/ioctl.h>
#include <unistd.h>
#endif

// Hand off the muOS framebuffer to a native SDL/Mali application. Pi KMS and
// desktop launches continue to use their existing display paths.
class FramebufferSession {
public:
    FramebufferSession() = default;
    FramebufferSession(const FramebufferSession &) = delete;
    FramebufferSession &operator=(const FramebufferSession &) = delete;
    ~FramebufferSession() { restore(); }

    bool active() const { return m_active; }

    bool begin(bool hideWindows = true)
    {
        if (m_active) {
            if (hideWindows)
                for (const auto &window : m_windows)
                    if (window) window->setVisible(false);
            return true;
        }
#ifdef Q_OS_LINUX
        if (qEnvironmentVariableIntValue("TATER_TUBE_DRM_HANDOFF") != 1) {
        m_fd = ::open("/dev/fb0", O_RDWR | O_CLOEXEC);
        if (m_fd < 0 || ::ioctl(m_fd, FBIOGET_VSCREENINFO, &m_saved) < 0) {
            qWarning("[FramebufferSession] Cannot save display state");
            if (m_fd >= 0)
                ::close(m_fd);
            m_fd = -1;
            return false;
        }
        }
        for (QWindow *window : QGuiApplication::allWindows()) {
            if (window && window->isVisible()) {
                m_windows.append(QPointer<QWindow>(window));
                if (hideWindows)
                    window->setVisible(false);
            }
        }
        RuntimePlatform::displayOwnership(true);
        m_active = true;
        return true;
#else
        return false;
#endif
    }

    void restore()
    {
        if (!m_active)
            return;
#ifdef Q_OS_LINUX
        if (m_fd >= 0) {
        fb_var_screeninfo current = {};
        if (::ioctl(m_fd, FBIOGET_VSCREENINFO, &current) == 0) {
            if (current.xres != m_saved.xres || current.yres != m_saved.yres
                    || current.xres_virtual != m_saved.xres_virtual
                    || current.yres_virtual != m_saved.yres_virtual
                    || current.bits_per_pixel != m_saved.bits_per_pixel) {
                m_saved.activate = FB_ACTIVATE_NOW;
                if (::ioctl(m_fd, FBIOPUT_VSCREENINFO, &m_saved) < 0)
                    qWarning("[FramebufferSession] Cannot restore display mode");
            }
            if (::ioctl(m_fd, FBIOPAN_DISPLAY, &m_saved) < 0)
                qWarning("[FramebufferSession] Cannot restore display offset");
        }
        ::close(m_fd);
        m_fd = -1;
        }
#endif
        RuntimePlatform::displayOwnership(false);
        for (const QPointer<QWindow> &window : m_windows) {
            if (window) {
                window->setVisible(true);
                window->requestUpdate();
            }
        }
        m_windows.clear();
        m_active = false;
    }

private:
    bool m_active = false;
    QVector<QPointer<QWindow>> m_windows;
#ifdef Q_OS_LINUX
    int m_fd = -1;
    fb_var_screeninfo m_saved = {};
#endif
};
