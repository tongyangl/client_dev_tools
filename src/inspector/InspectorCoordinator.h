#pragma once

#include "adb/AdbManager.h"
#include "inspector/ActivityStackParser.h"
#include "inspector/CodeLocatorParser.h"
#include "inspector/ViewTreeArena.h"

#include <QObject>
#include <QString>

#include <functional>
#include <memory>

namespace dl {

class InspectorCoordinator : public QObject {
    Q_OBJECT
public:
    explicit InspectorCoordinator(AdbManager* adbManager, QObject* parent = nullptr);

    void grabViewTree(const QString& serial, const QString& preferredEngine = QStringLiteral("auto"));
    void cancelPending();

    void applyRuntimeEdits(const QString& serial,
                           const QString& packageName,
                           const QString& memAddrHex,
                           const QVector<RuntimeEditOp>& ops,
                           std::function<void(bool ok, const QString& detail)> callback);

    void grabPageStack(const QString& serial,
                       std::function<void(bool ok, const PageStackSnapshot& snap, const QString& error)> callback);

signals:
    void grabStarted(const QString& serial, const QString& engine);
    void engineFallback(const QString& fromEngine, const QString& toEngine, const QString& reason);
    void viewTreeReady(std::shared_ptr<dl::ViewTreeArena> arena);
    void grabFailed(const QString& error);

private:
    void tryCodeLocator(uint64_t gen, const QString& serial, const QString& fgPkg, bool allowFallback);
    void tryUiAutomator(uint64_t gen, const QString& serial, const QString& fgPkg, bool allowFallback);
    void tryUiAutomatorCompressed(uint64_t gen, const QString& serial, const QString& fgPkg,
                                  const QString& prevErr, bool allowFallback);
    void tryDumpsysFallback(uint64_t gen, const QString& serial, const QString& fgPkg,
                            const QString& prevErr);

    AdbManager* m_adb = nullptr;
    uint64_t m_grabGeneration = 0;
};

} // namespace dl
