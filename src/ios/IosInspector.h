#pragma once

#include "inspector/ActivityStackParser.h"
#include "inspector/ViewTreeArena.h"
#include "ios/LookinProtocol.h"

#include <QHash>
#include <QObject>
#include <QString>

#include <atomic>
#include <functional>
#include <memory>

namespace dl {

class IosInspector : public QObject {
    Q_OBJECT
public:
    explicit IosInspector(QObject* parent = nullptr);

    void grabViewTree(const QString& udid, bool isSimulator, const QString& preferredEngine = QStringLiteral("auto"));
    void cancelPending();

    void applyRuntimeEdits(const QString& udid, bool isSimulator, const QString& preferredEngine,
                           const QVector<LookinAttrEdit>& edits,
                           std::function<void(bool ok, const QString& detail)> callback);

    void grabPageStack(const QString& udid, bool isSimulator, const QString& preferredEngine,
                       std::function<void(bool ok, const PageStackSnapshot& snap, const QString& error)> callback);

    PageStackSnapshot cachedPageStack(const QString& udid) const;

signals:
    void grabStarted(const QString& udid, const QString& engine);
    void viewTreeReady(std::shared_ptr<dl::ViewTreeArena> arena,
                       const QString& bundleId,
                       const QSize& screenPixelSize,
                       int densityDpi);
    void grabFailed(const QString& error);

private:
    std::atomic<uint64_t> m_requestId{0};
    QHash<QString, PageStackSnapshot> m_cachedStacks;
};

} // namespace dl
