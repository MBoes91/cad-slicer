#include "app/SpaceMouse.h"

#include <QApplication>
#include <QSettings>
#include <QTimer>
#include <QWidget>

#include <algorithm>
#include <vector>

#ifdef Q_OS_WIN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

SpaceMouse* SpaceMouse::instance()
{
    static SpaceMouse* s = new SpaceMouse;
    return s;
}

SpaceMouse::SpaceMouse() : m_timer(new QTimer(this))
{
    QSettings s;
    m_opt.speed = s.value("spacemouse/tempo", 1.0).toDouble();
    m_opt.pan = s.value("spacemouse/verschieben", true).toBool();
    m_opt.zoom = s.value("spacemouse/zoomen", true).toBool();
    m_opt.rotate = s.value("spacemouse/drehen", true).toBool();
    m_opt.dominant = s.value("spacemouse/dominant", false).toBool();
    m_opt.horizon = s.value("spacemouse/horizont", true).toBool();
    const int inv = s.value("spacemouse/umkehren", 0).toInt();
    for (int i = 0; i < 6; ++i) m_opt.invert[static_cast<size_t>(i)] = (inv >> i) & 1;
    m_timer->setInterval(15);
    connect(m_timer, &QTimer::timeout, this, &SpaceMouse::tick);
}

void SpaceMouse::setOptions(const fw::SpaceMouseOptions& o)
{
    m_opt = o;
    QSettings s;
    s.setValue("spacemouse/tempo", o.speed);
    s.setValue("spacemouse/verschieben", o.pan);
    s.setValue("spacemouse/zoomen", o.zoom);
    s.setValue("spacemouse/drehen", o.rotate);
    s.setValue("spacemouse/dominant", o.dominant);
    s.setValue("spacemouse/horizont", o.horizon);
    int inv = 0;
    for (int i = 0; i < 6; ++i) if (o.invert[static_cast<size_t>(i)]) inv |= 1 << i;
    s.setValue("spacemouse/umkehren", inv);
}

bool SpaceMouse::supported() const
{
#ifdef Q_OS_WIN
    return true;
#else
    return false;
#endif
}

void SpaceMouse::attach(QWidget* window)
{
    if (m_attached || !window) return;
#ifdef Q_OS_WIN
    RAWINPUTDEVICE rid{};
    rid.usUsagePage = 0x01; // Generic Desktop
    rid.usUsage = 0x08;     // Multi-axis Controller
    rid.dwFlags = RIDEV_INPUTSINK;
    rid.hwndTarget = reinterpret_cast<HWND>(window->winId());
    if (!RegisterRawInputDevices(&rid, 1, sizeof(rid))) return;
    qApp->installNativeEventFilter(this);
    m_attached = true;
    rescan();
#endif
}

void SpaceMouse::rescan()
{
    m_device.clear();
#ifdef Q_OS_WIN
    UINT count = 0;
    if (GetRawInputDeviceList(nullptr, &count, sizeof(RAWINPUTDEVICELIST)) != 0 || count == 0) return;
    std::vector<RAWINPUTDEVICELIST> list(count);
    if (GetRawInputDeviceList(list.data(), &count, sizeof(RAWINPUTDEVICELIST)) == static_cast<UINT>(-1)) return;
    for (UINT i = 0; i < count; ++i) {
        if (list[i].dwType != RIM_TYPEHID) continue;
        RID_DEVICE_INFO info{};
        info.cbSize = sizeof(info);
        UINT size = sizeof(info);
        if (GetRawInputDeviceInfoW(list[i].hDevice, RIDI_DEVICEINFO, &info, &size) == static_cast<UINT>(-1)) continue;
        if (!fw::isSpaceMouseVendor(info.hid.dwVendorId) || info.hid.usUsagePage != 0x01 || info.hid.usUsage != 0x08) continue;
        const std::string name = fw::spaceMouseName(info.hid.dwVendorId, info.hid.dwProductId);
        m_device = name.empty() ? QString("3Dconnexion-Gerät (%1)").arg(info.hid.dwProductId, 4, 16, QChar('0')) : QString::fromStdString(name);
        break;
    }
#endif
}

bool SpaceMouse::nativeEventFilter(const QByteArray& eventType, void* message, qintptr* result)
{
    Q_UNUSED(result);
#ifdef Q_OS_WIN
    if (eventType != "windows_generic_MSG") return false;
    const MSG* msg = static_cast<const MSG*>(message);
    if (msg->message != WM_INPUT) return false;
    UINT size = 0;
    const HRAWINPUT h = reinterpret_cast<HRAWINPUT>(msg->lParam);
    if (GetRawInputData(h, RID_INPUT, nullptr, &size, sizeof(RAWINPUTHEADER)) != 0 || size == 0) return false;
    std::vector<unsigned char> buf(size);
    if (GetRawInputData(h, RID_INPUT, buf.data(), &size, sizeof(RAWINPUTHEADER)) != size) return false;
    const RAWINPUT* in = reinterpret_cast<const RAWINPUT*>(buf.data());
    if (in->header.dwType != RIM_TYPEHID) return false;
    RID_DEVICE_INFO info{};
    info.cbSize = sizeof(info);
    UINT isize = sizeof(info);
    if (GetRawInputDeviceInfoW(in->header.hDevice, RIDI_DEVICEINFO, &info, &isize) == static_cast<UINT>(-1)) return false;
    if (!fw::isSpaceMouseVendor(info.hid.dwVendorId)) return false;
    if (m_device.isEmpty()) rescan();
    const DWORD n = in->data.hid.dwSizeHid;
    for (DWORD k = 0; k < in->data.hid.dwCount; ++k) handleReport(in->data.hid.bRawData + k * n, n);
#else
    Q_UNUSED(eventType);
    Q_UNUSED(message);
#endif
    return false; // Windows raeumt WM_INPUT selbst auf
}

void SpaceMouse::handleReport(const unsigned char* data, size_t size)
{
    uint32_t changed = 0;
    if (!fw::parseSpaceMouseReport(data, size, m_state, &changed)) return;
    for (int bit = 0; bit < 32; ++bit)
        if ((changed >> bit) & 1u && (m_state.buttons >> bit) & 1u) emit buttonPressed(bit);
    emit rawChanged();
    if (!m_timer->isActive()) {
        m_clock.restart();
        m_timer->start();
    }
}

void SpaceMouse::inject(const fw::SpaceMouseState& st)
{
    m_test = true;
    m_state.t = st.t;
    m_state.r = st.r;
    emit rawChanged();
    if (!m_timer->isActive()) {
        m_clock.restart();
        m_timer->start();
    }
}

void SpaceMouse::tick()
{
    const double dt = std::min(0.1, m_clock.restart() / 1000.0);
    const fw::SpaceMouseMotion m = fw::spaceMouseMotion(m_state, m_opt);
    if (m.idle()) {
        m_timer->stop();
        return;
    }
    // Nur wenn FormWerk vorne ist
    if (!m_test && !QApplication::activeWindow()) return;
    emit motion(m.tx, m.ty, m.tz, m.rx, m.ry, m.rz, dt);
}
