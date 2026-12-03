#include "hdc/HarmonyInspector.h"

#include "hdc/HarmonyStackParser.h"
#include "hdc/HarmonyUitestParser.h"

#include <QDir>
#include <QFile>
#include <QRandomGenerator>

namespace dl {

HarmonyInspector::HarmonyInspector(HdcManager* hdcManager, QObject* parent)
    : QObject(parent),
      m_hdc(hdcManager) {}

void HarmonyInspector::cancelPending() {
    ++m_grabGeneration;
}

void HarmonyInspector::grabViewTree(const QString& target, const QString& preferredEngine) {
    if (!m_hdc || target.isEmpty()) {
        emit grabFailed(QStringLiteral("未选择有效的 HarmonyOS NEXT 设备"));
        return;
    }

    const uint64_t gen = ++m_grabGeneration;
    const QString engine = preferredEngine.trimmed().toLower();
    emit grabStarted(target, engine.isEmpty() ? QStringLiteral("auto") : engine);

    if (engine == QStringLiteral("hidumper_arkui")) {
        tryHidumperArkUi(gen, target, {});
    } else if (engine == QStringLiteral("uitest")) {
        tryUitestJson(gen, target, false);
    } else {
        tryUitestJson(gen, target, true);
    }
}

void HarmonyInspector::tryUitestJson(uint64_t gen, const QString& target, bool allowFallback) {
    const QString remotePath = QStringLiteral("/data/local/tmp/dl_uitest_layout.json");
    const QString dumpCmd = QStringLiteral(
        "rm -f %1; uitest dumpLayout -p %1 -a 2>/dev/null || uitest dumpLayout -p %1 2>&1").arg(remotePath);

    m_hdc->runner()->runForTarget(
        target, {QStringLiteral("shell"), dumpCmd}, 12000,
        [this, gen, target, remotePath, allowFallback](const HdcCommandResult& res) {
            if (gen != m_grabGeneration) return;
            auto failOrFallback = [&](const QString& reason) {
                if (allowFallback) {
                    emit engineFallback(QStringLiteral("UITest JSON"), QStringLiteral("ArkUI Hidumper"), reason);
                    tryHidumperArkUi(gen, target, reason);
                } else {
                    emit grabFailed(QStringLiteral("UITest 抓树失败: ") + reason);
                }
            };

            if (!res.success) {
                failOrFallback(res.errorString.isEmpty() ? res.stderrText().trimmed() : res.errorString);
                return;
            }

            const QString localTmp = QDir::tempPath() + QStringLiteral("/dl_uitest_%1.json")
                                                            .arg(QRandomGenerator::global()->generate());
            m_hdc->runner()->runForTarget(
                target, {QStringLiteral("file"), QStringLiteral("recv"), remotePath, localTmp}, 8000,
                [this, gen, target, localTmp, allowFallback](const HdcCommandResult& recvRes) {
                    if (gen != m_grabGeneration) {
                        QFile::remove(localTmp);
                        return;
                    }
                    QFile f(localTmp);
                    QByteArray payload;
                    if (recvRes.success && f.open(QIODevice::ReadOnly)) {
                        payload = f.readAll();
                        f.close();
                    }
                    QFile::remove(localTmp);

                    auto arena = std::make_shared<ViewTreeArena>();
                    QString parseErr;
                    if (!payload.isEmpty() && HarmonyUitestParser::parseUitestJson(payload, *arena, &parseErr)) {
                        emit viewTreeReady(std::move(arena));
                        return;
                    }

                    const QString reason = !parseErr.isEmpty()
                                               ? parseErr
                                               : (recvRes.errorString.isEmpty() ? QStringLiteral("拉取 UITest JSON 失败") : recvRes.errorString);
                    if (allowFallback) {
                        emit engineFallback(QStringLiteral("UITest JSON"), QStringLiteral("ArkUI Hidumper"), reason);
                        tryHidumperArkUi(gen, target, reason);
                    } else {
                        emit grabFailed(reason);
                    }
                });
        });
}

void HarmonyInspector::tryHidumperArkUi(uint64_t gen, const QString& target, const QString& prevErr) {
    m_hdc->runner()->runForTarget(
        target, {QStringLiteral("shell"), QStringLiteral("hidumper -s WindowManagerService -a '-a'")}, 8000,
        [this, gen, target, prevErr](const HdcCommandResult& winRes) {
            if (gen != m_grabGeneration) return;
            const int focusWinId = winRes.success
                                       ? HarmonyUitestParser::extractFocusedWindowId(winRes.stdoutText())
                                       : -1;
            if (focusWinId < 0) {
                emit grabFailed(prevErr.isEmpty()
                                    ? QStringLiteral("ArkUI Hidumper 未找到焦点窗口 ID")
                                    : QStringLiteral("UITest 失败(%1)，且 Hidumper 未找到焦点窗口").arg(prevErr));
                return;
            }

            const QString elemCmd = QStringLiteral("hidumper -s WindowManagerService -a '-w %1 -element'").arg(focusWinId);
            m_hdc->runner()->runForTarget(
                target, {QStringLiteral("shell"), elemCmd}, 12000,
                [this, gen, prevErr](const HdcCommandResult& elemRes) {
                    if (gen != m_grabGeneration) return;
                    auto arena = std::make_shared<ViewTreeArena>();
                    QString parseErr;
                    if (elemRes.success &&
                        HarmonyUitestParser::parseHidumperElement(elemRes.stdoutText(), *arena, &parseErr)) {
                        emit viewTreeReady(std::move(arena));
                        return;
                    }
                    const QString err = !parseErr.isEmpty() ? parseErr : elemRes.errorString;
                    emit grabFailed(prevErr.isEmpty()
                                        ? QStringLiteral("ArkUI Hidumper 抓树失败: ") + err
                                        : QStringLiteral("UITest 与 ArkUI Hidumper 均失败（%1 / %2）").arg(prevErr, err));
                });
        });
}

void HarmonyInspector::grabPageStack(
    const QString& target,
    std::function<void(bool, const PageStackSnapshot&, const QString&)> callback) {
    if (!m_hdc || target.isEmpty()) {
        if (callback) callback(false, {}, QStringLiteral("未选择有效的 HarmonyOS NEXT 设备"));
        return;
    }
    const QString cmd = HarmonyStackParser::buildCombinedCommand();
    m_hdc->runner()->runForTarget(target, {QStringLiteral("shell"), cmd}, 10000,
                                  [cb = std::move(callback)](const HdcCommandResult& res) {
                                      if (!res.success) {
                                          if (cb) cb(false, {}, res.errorString.isEmpty() ? res.stderrText().trimmed() : res.errorString);
                                          return;
                                      }
                                      PageStackSnapshot snap = HarmonyStackParser::parseCombinedDump(res.stdoutText());
                                      if (cb) cb(true, snap, {});
                                  });
}

} // namespace dl
