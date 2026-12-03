#include "ios/IosInspector.h"

#include <QPointer>

#include <thread>

namespace dl {

IosInspector::IosInspector(QObject* parent) : QObject(parent) {}

void IosInspector::cancelPending() {
    m_requestId.fetch_add(1);
}

PageStackSnapshot IosInspector::cachedPageStack(const QString& udid) const {
    return m_cachedStacks.value(udid);
}

void IosInspector::grabViewTree(const QString& udid, bool isSimulator, const QString& preferredEngine) {
    if (udid.isEmpty()) {
        emit grabFailed(QStringLiteral("未选择有效的 iOS 设备"));
        return;
    }

    const uint64_t reqId = m_requestId.fetch_add(1) + 1;
    emit grabStarted(udid, preferredEngine.isEmpty() ? QStringLiteral("auto") : preferredEngine);

    QPointer<IosInspector> guard(this);
    std::thread([guard, reqId, udid, isSimulator, preferredEngine]() {
        LookinGrabResult res = LookinProtocol::grabHierarchy(udid, isSimulator, preferredEngine);
        if (!guard) return;
        QMetaObject::invokeMethod(
            guard.data(),
            [guard, reqId, udid, res = std::move(res)]() mutable {
                if (!guard || reqId != guard->m_requestId.load()) return;
                if (res.ok && res.arena) {
                    if (!res.pageStack.tasks.isEmpty() || !res.pageStack.windows.isEmpty()) {
                        guard->m_cachedStacks.insert(udid, res.pageStack);
                    }
                    emit guard->viewTreeReady(std::move(res.arena), res.bundleId,
                                              res.screenPixelSize, res.densityDpi);
                } else {
                    emit guard->grabFailed(res.error.isEmpty() ? QStringLiteral("Lookin 抓树失败") : res.error);
                }
            },
            Qt::QueuedConnection);
    }).detach();
}

void IosInspector::applyRuntimeEdits(const QString& udid, bool isSimulator,
                                     const QString& preferredEngine,
                                     const QVector<LookinAttrEdit>& edits,
                                     std::function<void(bool, const QString&)> callback) {
    if (udid.isEmpty()) {
        if (callback) callback(false, QStringLiteral("未选择有效的 iOS 设备"));
        return;
    }

    QPointer<IosInspector> guard(this);
    std::thread([guard, udid, isSimulator, preferredEngine, edits, cb = std::move(callback)]() mutable {
        QString err;
        const bool ok = LookinProtocol::applyRuntimeEdits(udid, isSimulator, preferredEngine, edits, &err);
        if (!guard) return;
        QMetaObject::invokeMethod(
            guard.data(),
            [ok, err, cb = std::move(cb)]() {
                if (cb) cb(ok, ok ? QStringLiteral("已应用 Lookin 运行时属性修改") : err);
            },
            Qt::QueuedConnection);
    }).detach();
}

void IosInspector::grabPageStack(
    const QString& udid, bool isSimulator, const QString& preferredEngine,
    std::function<void(bool, const PageStackSnapshot&, const QString&)> callback) {
    if (udid.isEmpty()) {
        if (callback) callback(false, {}, QStringLiteral("未选择有效的 iOS 设备"));
        return;
    }

    QPointer<IosInspector> guard(this);
    std::thread([guard, udid, isSimulator, preferredEngine, cb = std::move(callback)]() mutable {
        LookinGrabResult res = LookinProtocol::grabHierarchy(udid, isSimulator, preferredEngine);
        if (!guard) return;
        QMetaObject::invokeMethod(
            guard.data(),
            [guard, udid, res = std::move(res), cb = std::move(cb)]() {
                if (!guard) return;
                if (res.ok) {
                    guard->m_cachedStacks.insert(udid, res.pageStack);
                    if (cb) cb(true, res.pageStack, {});
                } else if (guard->m_cachedStacks.contains(udid)) {
                    if (cb) cb(true, guard->m_cachedStacks.value(udid),
                               QStringLiteral("使用最近缓存的页面栈（实时抓取失败: %1）").arg(res.error));
                } else {
                    if (cb) cb(false, {}, res.error);
                }
            },
            Qt::QueuedConnection);
    }).detach();
}

} // namespace dl
