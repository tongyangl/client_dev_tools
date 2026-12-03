#include "inspector/InspectorCoordinator.h"

#include "inspector/DumpsysViewParser.h"
#include "inspector/UiAutomatorParser.h"

#include <QJsonObject>

namespace dl {

InspectorCoordinator::InspectorCoordinator(AdbManager* adbManager, QObject* parent)
    : QObject(parent),
      m_adb(adbManager) {}

void InspectorCoordinator::cancelPending() {
    ++m_grabGeneration;
}

void InspectorCoordinator::grabViewTree(const QString& serial, const QString& preferredEngine) {
    if (!m_adb || serial.isEmpty()) {
        emit grabFailed(QStringLiteral("未选择有效的 Android 设备"));
        return;
    }

    const uint64_t gen = ++m_grabGeneration;
    const QString engine = preferredEngine.trimmed().toLower();
    emit grabStarted(serial, engine.isEmpty() ? QStringLiteral("auto") : engine);

    m_adb->queryForegroundActivity(serial, [this, gen, serial, engine](const QString& fgPkg, const QString&) {
        if (gen != m_grabGeneration) return;
        if (engine == QStringLiteral("uiautomator")) {
            tryUiAutomator(gen, serial, fgPkg, false);
        } else if (engine == QStringLiteral("codelocator")) {
            tryCodeLocator(gen, serial, fgPkg, false);
        } else {
            tryCodeLocator(gen, serial, fgPkg, true);
        }
    });
}

void InspectorCoordinator::tryCodeLocator(uint64_t gen, const QString& serial,
                                          const QString& fgPkg, bool allowFallback) {
    QJsonObject argsObj;
    argsObj.insert(QStringLiteral("codeLocator_need_color"), QStringLiteral("false"));
    argsObj.insert(QStringLiteral("codeLocator_save_to_file"), QStringLiteral("true"));
    const QString b64Args = CodeLocatorParser::encodeShellArgs(argsObj);

    QStringList cmd = {
        QStringLiteral("shell"), QStringLiteral("am"), QStringLiteral("broadcast"),
        QStringLiteral("-a"), QStringLiteral("com.bytedance.tools.codelocator.action_debug_layout_info"),
    };
    if (!fgPkg.isEmpty()) {
        cmd << QStringLiteral("-p") << fgPkg;
    }
    cmd << QStringLiteral("--es") << QStringLiteral("codeLocator_shell_args") << b64Args;

    m_adb->runner()->runForDevice(
        serial, cmd, 10000,
        [this, gen, serial, fgPkg, allowFallback](const AdbCommandResult& res) {
            if (gen != m_grabGeneration) return;

            auto failOrFallback = [&](const QString& reason) {
                if (allowFallback) {
                    emit engineFallback(QStringLiteral("CodeLocator"), QStringLiteral("UIAutomator"), reason);
                    tryUiAutomator(gen, serial, fgPkg, true);
                } else {
                    emit grabFailed(QStringLiteral("CodeLocator 抓树失败: ") + reason);
                }
            };

            if (!res.success) {
                failOrFallback(res.errorString.isEmpty() ? res.stderrText().trimmed() : res.errorString);
                return;
            }

            const CodeLocatorBroadcastData bc = CodeLocatorParser::extractBroadcastData(res.stdoutText());
            if (!bc.ok) {
                failOrFallback(bc.error);
                return;
            }

            if (!bc.isFilePath) {
                auto arena = std::make_shared<ViewTreeArena>();
                QString parseErr;
                if (CodeLocatorParser::parse(bc.inlinePayload, *arena, &parseErr)) {
                    emit viewTreeReady(std::move(arena));
                } else {
                    failOrFallback(parseErr);
                }
                return;
            }

            const QString readScript = CodeLocatorParser::buildRemoteFileReadScript(bc.filePath);
            m_adb->runner()->runForDevice(
                serial, {QStringLiteral("shell"), readScript}, 8000,
                [this, gen, serial, fgPkg, allowFallback](const AdbCommandResult& fileRes) {
                    if (gen != m_grabGeneration) return;
                    const QByteArray payload = fileRes.stdoutData;
                    if (!fileRes.success || payload.trimmed().isEmpty() ||
                        payload.contains("DL_FILE_NOT_FOUND")) {
                        const QString reason = QStringLiteral("无法读取 CodeLocator 结果文件");
                        if (allowFallback) {
                            emit engineFallback(QStringLiteral("CodeLocator"), QStringLiteral("UIAutomator"), reason);
                            tryUiAutomator(gen, serial, fgPkg, true);
                        } else {
                            emit grabFailed(reason);
                        }
                        return;
                    }

                    auto arena = std::make_shared<ViewTreeArena>();
                    QString parseErr;
                    if (CodeLocatorParser::parse(payload, *arena, &parseErr)) {
                        emit viewTreeReady(std::move(arena));
                    } else if (allowFallback) {
                        emit engineFallback(QStringLiteral("CodeLocator"), QStringLiteral("UIAutomator"), parseErr);
                        tryUiAutomator(gen, serial, fgPkg, true);
                    } else {
                        emit grabFailed(parseErr);
                    }
                });
        });
}

void InspectorCoordinator::tryUiAutomator(uint64_t gen, const QString& serial,
                                          const QString& fgPkg, bool allowFallback) {
    m_adb->runner()->runForDevice(
        serial, {QStringLiteral("exec-out"), QStringLiteral("uiautomator"), QStringLiteral("dump"), QStringLiteral("/dev/tty")},
        15000,
        [this, gen, serial, fgPkg, allowFallback](const AdbCommandResult& res) {
            if (gen != m_grabGeneration) return;
            auto arena = std::make_shared<ViewTreeArena>();
            QString parseErr;
            if (res.success && UiAutomatorParser::parse(res.stdoutData, *arena, &parseErr)) {
                emit viewTreeReady(std::move(arena));
                return;
            }
            const QString err = !parseErr.isEmpty()
                                    ? parseErr
                                    : (res.errorString.isEmpty() ? res.stderrText().trimmed() : res.errorString);
            tryUiAutomatorCompressed(gen, serial, fgPkg, err, allowFallback);
        });
}

void InspectorCoordinator::tryUiAutomatorCompressed(uint64_t gen, const QString& serial,
                                                    const QString& fgPkg, const QString& prevErr,
                                                    bool allowFallback) {
    const QString script = QStringLiteral(
        "rm -f /data/local/tmp/dl_uidump.xml; "
        "out=$(uiautomator dump --compressed /data/local/tmp/dl_uidump.xml 2>&1); "
        "if [ -s /data/local/tmp/dl_uidump.xml ]; then cat /data/local/tmp/dl_uidump.xml; "
        "else echo \"$out\" >&2; exit 1; fi");

    m_adb->runner()->runForDevice(
        serial, {QStringLiteral("shell"), script}, 18000,
        [this, gen, serial, fgPkg, prevErr, allowFallback](const AdbCommandResult& res) {
            if (gen != m_grabGeneration) return;
            auto arena = std::make_shared<ViewTreeArena>();
            QString parseErr;
            if (res.success && UiAutomatorParser::parse(res.stdoutData, *arena, &parseErr)) {
                emit viewTreeReady(std::move(arena));
                return;
            }
            const QString reason = !parseErr.isEmpty()
                                       ? parseErr
                                       : (!res.stderrText().trimmed().isEmpty() ? res.stderrText().trimmed() : prevErr);
            if (allowFallback) {
                emit engineFallback(QStringLiteral("UIAutomator"), QStringLiteral("Dumpsys"), reason);
                tryDumpsysFallback(gen, serial, fgPkg, reason);
            } else {
                emit grabFailed(QStringLiteral("UIAutomator 抓树失败: ") + reason);
            }
        });
}

void InspectorCoordinator::tryDumpsysFallback(uint64_t gen, const QString& serial,
                                              const QString& fgPkg, const QString& prevErr) {
    m_adb->runner()->runForDevice(
        serial, {QStringLiteral("shell"), QStringLiteral("dumpsys"), QStringLiteral("activity"), QStringLiteral("top")},
        8000,
        [this, gen, fgPkg, prevErr](const AdbCommandResult& res) {
            if (gen != m_grabGeneration) return;
            auto arena = std::make_shared<ViewTreeArena>();
            QString parseErr;
            if (res.success && DumpsysViewParser::parse(res.stdoutText(), fgPkg, *arena, &parseErr)) {
                emit viewTreeReady(std::move(arena));
                return;
            }
            const QString err = !parseErr.isEmpty() ? parseErr : res.errorString;
            emit grabFailed(QStringLiteral("所有抓树引擎均失败（UIAutomator: %1；Dumpsys: %2）").arg(prevErr, err));
        });
}

void InspectorCoordinator::applyRuntimeEdits(const QString& serial,
                                             const QString& packageName,
                                             const QString& memAddrHex,
                                             const QVector<RuntimeEditOp>& ops,
                                             std::function<void(bool, const QString&)> callback) {
    if (!m_adb || serial.isEmpty()) {
        if (callback) callback(false, QStringLiteral("未选择有效的 Android 设备"));
        return;
    }

    QString buildErr;
    const QString b64Args = CodeLocatorParser::buildChangeViewShellArgs(memAddrHex, ops, &buildErr);
    if (b64Args.isEmpty()) {
        if (callback) callback(false, buildErr);
        return;
    }

    QStringList cmd = {
        QStringLiteral("shell"), QStringLiteral("am"), QStringLiteral("broadcast"),
        QStringLiteral("-a"), QStringLiteral("com.bytedance.tools.codelocator.action_change_view_info"),
    };
    if (!packageName.isEmpty()) {
        cmd << QStringLiteral("-p") << packageName;
    }
    cmd << QStringLiteral("--es") << QStringLiteral("codeLocator_shell_args") << b64Args;

    m_adb->runner()->runForDevice(serial, cmd, 6000, [cb = std::move(callback)](const AdbCommandResult& res) {
        if (!res.success) {
            if (cb) cb(false, res.errorString.isEmpty() ? res.stderrText().trimmed() : res.errorString);
            return;
        }
        const QString out = res.stdoutText();
        const bool ok = out.contains(QStringLiteral("Broadcast completed:"));
        if (cb) cb(ok, ok ? QStringLiteral("已应用运行时属性修改") : QStringLiteral("未收到 CodeLocator 修改响应"));
    });
}

void InspectorCoordinator::grabPageStack(
    const QString& serial,
    std::function<void(bool, const PageStackSnapshot&, const QString&)> callback) {
    if (!m_adb || serial.isEmpty()) {
        if (callback) callback(false, {}, QStringLiteral("未选择有效的 Android 设备"));
        return;
    }

    const QString cmd = ActivityStackParser::buildCombinedDumpsysCommand();
    m_adb->runner()->runForDevice(serial, {QStringLiteral("shell"), cmd}, 8000,
                                  [cb = std::move(callback)](const AdbCommandResult& res) {
                                      if (!res.success) {
                                          if (cb) cb(false, {}, res.errorString.isEmpty() ? res.stderrText().trimmed() : res.errorString);
                                          return;
                                      }
                                      PageStackSnapshot snap = ActivityStackParser::parseCombinedDump(res.stdoutText());
                                      if (cb) cb(true, snap, {});
                                  });
}

} // namespace dl
