#pragma once

#include "hdc/HdcManager.h"
#include "inspector/ActivityStackParser.h"
#include "inspector/ViewTreeArena.h"

#include <QObject>
#include <QString>

#include <functional>
#include <memory>

namespace dl {

class HarmonyInspector : public QObject {
    Q_OBJECT
public:
    explicit HarmonyInspector(HdcManager* hdcManager, QObject* parent = nullptr);

    void grabViewTree(const QString& target, const QString& preferredEngine = QStringLiteral("auto"));
    void cancelPending();

    void grabPageStack(const QString& target,
                       std::function<void(bool ok, const PageStackSnapshot& snap, const QString& error)> callback);

signals:
    void grabStarted(const QString& target, const QString& engine);
    void engineFallback(const QString& fromEngine, const QString& toEngine, const QString& reason);
    void viewTreeReady(std::shared_ptr<dl::ViewTreeArena> arena);
    void grabFailed(const QString& error);

private:
    void tryUitestJson(uint64_t gen, const QString& target, bool allowFallback);
    void tryHidumperArkUi(uint64_t gen, const QString& target, const QString& prevErr);

    HdcManager* m_hdc = nullptr;
    uint64_t m_grabGeneration = 0;
};

} // namespace dl
