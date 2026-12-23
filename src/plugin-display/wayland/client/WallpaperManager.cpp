// SPDX-FileCopyrightText: 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include "WallpaperManager.h"

#include "WayQtLogging.h"
#include "WayQtUtils.h"

#include <QDebug>
#include <QLoggingCategory>

// ── WQt::Wallpaper ───────────────────────────────────────────────────

static inline quintptr proxyId(const void *obj)
{
    return obj ? static_cast<quintptr>(wl_proxy_get_id(
                       reinterpret_cast<struct wl_proxy *>(const_cast<void *>(obj))))
               : 0;
}

WQt::Wallpaper::Wallpaper(struct ::treeland_wallpaper_v1 *object, wl_output *output, QObject *parent)
    : QObject(parent)
    , QtWayland::treeland_wallpaper_v1(object)
    , mOutput(output)
{
    qCInfo(DccWayQt) << "Wallpaper constructed this" << this
                     << "objId" << proxyId(object)
                     << "output" << output << "outputId" << proxyId(output);
}

WQt::Wallpaper::~Wallpaper()
{
    const bool alive = WQt::Utils::isOutputAlive(mOutput);
    qCInfo(DccWayQt) << "Wallpaper destroyed this" << this
                     << "objId" << proxyId(object())
                     << "output" << mOutput << "outputId" << proxyId(mOutput)
                     << "alive" << alive
                     << "initialized" << isInitialized();
    if (!isInitialized())
        return;
    if (alive) {
        qCInfo(DccWayQt) << "Wallpaper destructor sending destroy objId" << proxyId(object());
        QtWayland::treeland_wallpaper_v1::destroy();
    } else {
        // The wl_output is already gone, so the compositor invalidated this
        // object together with it. Sending destroy() would make the
        // wallpaper manager raise "Invalid output resource" (fatal).
        qCInfo(DccWayQt) << "Wallpaper destructor dropping dead output proxy without destroy objId" << proxyId(object());
        wl_proxy_destroy(reinterpret_cast<struct wl_proxy *>(object()));
    }
}

bool WQt::Wallpaper::isValid() const
{
    return isInitialized();
}

wl_output *WQt::Wallpaper::output() const
{
    return mOutput;
}

QString WQt::Wallpaper::fileSource() const
{
    return mFileSource;
}

uint32_t WQt::Wallpaper::sourceType() const
{
    return mSourceType;
}

void WQt::Wallpaper::treeland_wallpaper_v1_changed(uint32_t role, uint32_t sourceType, const QString &fileSource)
{
    qCInfo(DccWayQt) << "Wallpaper changed:" << mOutput << "objId" << proxyId(object())
                     << "role:" << role << "sourceType:" << sourceType << fileSource;
    mSourceType = sourceType;
    mFileSource = fileSource;
    Q_EMIT changed(mFileSource, mSourceType, role);
}

void WQt::Wallpaper::treeland_wallpaper_v1_failed(const QString &source, uint32_t error)
{
    qCWarning(DccWayQt) << "Wallpaper failed:" << source << "error:" << error
                        << "objId" << proxyId(object());
    Q_EMIT failed(source, error);
}

// ── WQt::WallpaperManager ────────────────────────────────────────────

WQt::WallpaperManager::WallpaperManager(QObject *parent)
    : QWaylandClientExtensionTemplate<WQt::WallpaperManager>(1)
{
    setParent(parent);
    qCInfo(DccWayQt) << "WallpaperManager created this" << this;
}

WQt::WallpaperManager::~WallpaperManager()
{
    for (auto *wp : mWallpapers) {
        disconnect(wp, &QObject::destroyed, this, nullptr);
    }
    qDeleteAll(mWallpapers);

    if (isInitialized())
        QtWayland::treeland_wallpaper_manager_v1::destroy();
}

WQt::Wallpaper *WQt::WallpaperManager::getWallpaper(wl_output *output)
{
    if (!output)
        return nullptr;

    void *key = reinterpret_cast<void *>(output);
    if (mWallpapers.contains(key))
        return mWallpapers.value(key);

    // Never name an output whose global the compositor already removed: the
    // request is answered with a fatal protocol error on the whole connection.
    if (!WQt::Utils::isOutputAlive(output)) {
        qCWarning(DccWayQt) << "skipping get_treeland_wallpaper for a removed output" << output;
        return nullptr;
    }
    qCInfo(DccWayQt) << "getWallpaper this" << this << "output" << output
                     << "outputId" << proxyId(output)
                     << "mgrId" << proxyId(object())
                     << "alive" << WQt::Utils::isOutputAlive(output);

    // Temporarily disabled for soak testing: the request can race with output
    // removal and trigger a fatal protocol error.
    // auto *obj = QtWayland::treeland_wallpaper_manager_v1::get_treeland_wallpaper(output, nullptr);
    struct ::treeland_wallpaper_v1 *obj = nullptr;
    qCInfo(DccWayQt) << "getWallpaper requested new_id obj" << obj
                     << "objId" << proxyId(obj) << "for outputId" << proxyId(output);
    if (!obj)
        return nullptr;

    auto *wallpaper = new WQt::Wallpaper(obj, output, this);
    qCInfo(DccWayQt) << "getWallpaper created wallpaper" << wallpaper
                     << "obj" << obj << "output" << output
                     << "this" << this;
    connect(wallpaper, &QObject::destroyed, this, [this, key]() {
        mWallpapers.remove(key);
    });
    mWallpapers.insert(key, wallpaper);
    return wallpaper;
}

void WQt::WallpaperManager::removeWallpaper(wl_output *output)
{
    if (!output) {
        return;
    }

    void *key = reinterpret_cast<void *>(output);
    auto *wallpaper = mWallpapers.take(key);
    if (!wallpaper)
        return;

    // The compositor already dropped the wl_output global, so the context is
    // destroyed here rather than through the destroyed() hook above.
    qCInfo(DccWayQt) << "removeWallpaper this" << this << "output" << output
                     << "outputId" << proxyId(output)
                     << "alive" << WQt::Utils::isOutputAlive(output)
                     << "wallpaper" << wallpaper
                     << "wpObjId" << (wallpaper ? proxyId(wallpaper->object()) : 0);
    disconnect(wallpaper, &QObject::destroyed, this, nullptr);
    wallpaper->deleteLater();
}
