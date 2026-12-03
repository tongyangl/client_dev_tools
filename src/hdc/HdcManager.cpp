#include "hdc/HdcManager.h"

#include <QDir>
#include <QFile>
#include <QImage>
#include <QRandomGenerator>
#include <QRegularExpression>
#include <QTemporaryFile>
#include <QTimer>

#include <cmath>

namespace dl {

HdcManager::HdcManager(QObject* parent)
    : QObject(parent),
      m_runner(new HdcCommandRunner(this)),
      m_pollTimer(new QTimer(this)) {
    m_pollTimer->setInterval(1800);
    connect(m_pollTimer, &QTimer::timeout, this, &HdcManager::pollTargets);
}

HdcManager::~HdcManager() {
    stop();
}

void HdcManager::setHdcPath(const QString& path) {
    m_runner->setHdcPath(path);
}

void HdcManager::start() {
    if (m_started) return;
    m_started = true;
    if (m_runner->hdcPath().isEmpty()) return;
    pollTargets();
    m_pollTimer->start();
}

void HdcManager::stop() {
    m_started = false;
    m_pollTimer->stop();
}

QVector<DeviceInfo> HdcManager::devices() const {
    QVector<DeviceInfo> out;
    out.reserve(m_order.size());
    for (const QString& t : m_order) {
        auto it = m_devices.constFind(t);
        if (it != m_devices.constEnd()) {
            out.push_back(it.value());
        }
    }
    return out;
}

DeviceInfo HdcManager::deviceByTarget(const QString& target) const {
    return m_devices.value(target);
}

void HdcManager::updateDeviceDisplayMetrics(const QString& target, const QSize& screenSize, int densityDpi) {
    auto it = m_devices.find(target);
    if (it == m_devices.end()) return;
    bool changed = false;
    if (!screenSize.isEmpty() && it->screenSize != screenSize) {
        it->screenSize = screenSize;
        changed = true;
    }
    if (densityDpi >= 120 && densityDpi <= 1200 && it->densityDpi != densityDpi) {
        it->densityDpi = densityDpi;
        changed = true;
    }
    if (changed) {
        emit devicesChanged(devices());
    }
}

QStringList HdcManager::parseListTargetsOutput(const QString& output) {
    QStringList targets;
    const QStringList lines = output.split(QLatin1Char('\n'), Qt::SkipEmptyParts);
    for (const QString& raw : lines) {
        const QString line = raw.trimmed();
        if (line.isEmpty()) continue;
        if (line.startsWith(QStringLiteral("[Empty]"), Qt::CaseInsensitive) ||
            line.startsWith(QStringLiteral("[Fail]"), Qt::CaseInsensitive) ||
            line.contains(QStringLiteral("[Empty]"), Qt::CaseInsensitive)) {
            continue;
        }
        const QString target = line.section(QLatin1Char('\t'), 0, 0).section(QLatin1Char(' '), 0, 0).trimmed();
        if (!target.isEmpty() && !targets.contains(target)) {
            targets.push_back(target);
        }
    }
    return targets;
}

void HdcManager::parseDisplayInfo(const QString& dumpText, QSize& outSize, int& outDensityDpi) {
    static const QRegularExpression whBracketRe(
        QStringLiteral(R"(\[\s*0\s*,\s*0\s*,\s*(\d+)\s*,\s*(\d+)\s*\])"));
    static const QRegularExpression whPairRe(
        QStringLiteral(R"((?:width|RenderSize|PhysicalSize|ScreenSize)[^0-9]*(\d+)\s*[xX*,]\s*(\d+))"),
        QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression dpiRe(
        QStringLiteral(R"(densityDpi\s*[:=]\s*(\d+))"), QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression ratioRe(
        QStringLiteral(R"(density(?:Ratio|Pixels|VirtualPixelRatio)?\s*[:=]\s*([0-9]+(?:\.[0-9]+)?))"),
        QRegularExpression::CaseInsensitiveOption);

    if (outSize.isEmpty()) {
        auto m = whPairRe.match(dumpText);
        if (m.hasMatch()) {
            const int w = m.captured(1).toInt();
            const int h = m.captured(2).toInt();
            if (w >= 200 && h >= 200) {
                outSize = QSize(w, h);
            }
        }
    }
    if (outSize.isEmpty()) {
        auto m = whBracketRe.match(dumpText);
        if (m.hasMatch()) {
            const int w = m.captured(1).toInt();
            const int h = m.captured(2).toInt();
            if (w >= 200 && h >= 200) {
                outSize = QSize(w, h);
            }
        }
    }

    auto dm = dpiRe.match(dumpText);
    if (dm.hasMatch()) {
        const int dpi = dm.captured(1).toInt();
        if (dpi >= 120 && dpi <= 1200) {
            outDensityDpi = dpi;
            return;
        }
    }

    auto rm = ratioRe.match(dumpText);
    if (rm.hasMatch()) {
        const double r = rm.captured(1).toDouble();
        if (r >= 0.75 && r <= 6.0) {
            outDensityDpi = static_cast<int>(std::lround(r * 160.0));
        }
    }
}

void HdcManager::pollTargets() {
    if (!m_started || m_pollInFlight || m_runner->hdcPath().isEmpty()) return;
    m_pollInFlight = true;

    m_runner->runAsync({QStringLiteral("list"), QStringLiteral("targets")}, 3000,
                       [this](const HdcCommandResult& res) {
                           m_pollInFlight = false;
                           if (!m_started) return;

                           const QStringList targets = res.success ? parseListTargetsOutput(res.stdoutText()) : QStringList();
                           QHash<QString, DeviceInfo> next;
                           QStringList needMeta;

                           for (const QString& t : targets) {
                               DeviceInfo info = m_devices.value(t);
                               const bool isNew = !m_devices.contains(t);
                               info.platform = DevicePlatform::HarmonyNext;
                               info.serial = t;
                               info.state = QStringLiteral("device");
                               if (info.densityDpi <= 0) {
                                   info.densityDpi = 480; // 3x vp default
                               }
                               next.insert(t, info);
                               if (isNew || info.model.isEmpty()) {
                                   needMeta << t;
                               }
                           }

                           const bool listChanged = (targets != m_order);
                           m_devices = std::move(next);
                           m_order = targets;
                           if (listChanged) {
                               emit devicesChanged(devices());
                           }
                           for (const QString& t : needMeta) {
                               refreshDeviceMetadata(t);
                           }
                       });
}

void HdcManager::refreshDeviceMetadata(const QString& target) {
    const QString cmd = QStringLiteral(
        "echo MODEL=$(param get const.product.model 2>/dev/null);"
        "echo NAME=$(param get const.product.name 2>/dev/null);"
        "echo VER=$(param get const.product.software.version 2>/dev/null);"
        "echo FULL=$(param get const.ohos.fullname 2>/dev/null);"
        "echo ===DISPLAY===;"
        "hidumper -s DisplayManagerService -a '-a' 2>/dev/null");

    m_runner->runForTarget(target, {QStringLiteral("shell"), cmd}, 6000,
                           [this, target](const HdcCommandResult& res) {
                               if (!res.success || !m_devices.contains(target)) return;
                               DeviceInfo& info = m_devices[target];
                               const QString text = res.stdoutText();
                               const qsizetype dispIdx = text.indexOf(QStringLiteral("===DISPLAY==="));
                               const QString header = dispIdx >= 0 ? text.left(dispIdx) : text;
                               const QString disp = dispIdx >= 0 ? text.mid(dispIdx + 13) : QString();

                               QString model, name, ver, full;
                               for (const QString& raw : header.split(QLatin1Char('\n'))) {
                                   const QString line = raw.trimmed();
                                   if (line.startsWith(QStringLiteral("MODEL="))) model = line.mid(6).trimmed();
                                   else if (line.startsWith(QStringLiteral("NAME="))) name = line.mid(5).trimmed();
                                   else if (line.startsWith(QStringLiteral("VER="))) ver = line.mid(4).trimmed();
                                   else if (line.startsWith(QStringLiteral("FULL="))) full = line.mid(5).trimmed();
                               }
                               info.model = !name.isEmpty() ? name : (!model.isEmpty() ? model : info.model);
                               info.product = model;
                               info.androidVersion = !ver.isEmpty() ? ver : full;

                               QSize parsedSize = info.screenSize;
                               int parsedDpi = info.densityDpi;
                               parseDisplayInfo(disp, parsedSize, parsedDpi);
                               if (!parsedSize.isEmpty()) info.screenSize = parsedSize;
                               if (parsedDpi > 0) info.densityDpi = parsedDpi;

                               emit devicesChanged(devices());
                           });
}

void HdcManager::installHap(const QString& target, const QString& hapPath,
                            std::function<void(bool, const QString&)> callback) {
    m_runner->runForTarget(
        target, {QStringLiteral("install"), QStringLiteral("-r"), QStringLiteral("-d"), hapPath}, 90000,
        [this, target, hapPath, cb = std::move(callback)](const HdcCommandResult& res) mutable {
            const QString out = (res.stdoutText() + QLatin1Char('\n') + res.stderrText()).trimmed();
            if (res.success && !out.contains(QStringLiteral("error"), Qt::CaseInsensitive)) {
                if (cb) cb(true, out.isEmpty() ? QStringLiteral("安装成功") : out);
                return;
            }
            if (out.contains(QStringLiteral("unknown option"), Qt::CaseInsensitive) ||
                out.contains(QStringLiteral("invalid"), Qt::CaseInsensitive)) {
                m_runner->runForTarget(
                    target, {QStringLiteral("install"), QStringLiteral("-r"), hapPath}, 90000,
                    [cb = std::move(cb)](const HdcCommandResult& res2) {
                        const QString out2 = (res2.stdoutText() + QLatin1Char('\n') + res2.stderrText()).trimmed();
                        if (cb) cb(res2.success, out2.isEmpty() ? res2.errorString : out2);
                    });
                return;
            }
            if (cb) cb(false, out.isEmpty() ? res.errorString : out);
        });
}

void HdcManager::clearAppData(const QString& target, const QString& bundleName,
                              std::function<void(bool, const QString&)> callback) {
    const QString cmd = QStringLiteral("bm clean -n %1 -c; bm clean -n %1 -d").arg(shellQuote(bundleName));
    m_runner->runForTarget(target, {QStringLiteral("shell"), cmd}, 8000,
                           [cb = std::move(callback)](const HdcCommandResult& res) {
                               const QString out = (res.stdoutText() + res.stderrText()).trimmed();
                               if (cb) cb(res.success, out.isEmpty() ? res.errorString : out);
                           });
}

void HdcManager::forceStopApp(const QString& target, const QString& bundleName,
                              std::function<void(bool, const QString&)> callback) {
    const QString cmd = QStringLiteral("aa force-stop %1").arg(shellQuote(bundleName));
    m_runner->runForTarget(target, {QStringLiteral("shell"), cmd}, 5000,
                           [cb = std::move(callback)](const HdcCommandResult& res) {
                               if (cb) cb(res.success, res.success ? QStringLiteral("已强杀应用") : res.errorString);
                           });
}

void HdcManager::setLayoutBounds(const QString& target, bool enabled,
                                 std::function<void(bool, const QString&)> callback) {
    const QString cmd = QStringLiteral("param set debug.arkui.layoutboard.enabled %1")
                            .arg(enabled ? QStringLiteral("true") : QStringLiteral("false"));
    m_runner->runForTarget(target, {QStringLiteral("shell"), cmd}, 5000,
                           [cb = std::move(callback)](const HdcCommandResult& res) {
                               if (cb) cb(res.success, res.success ? QStringLiteral("已切换 ArkUI 布局边界") : res.errorString);
                           });
}

void HdcManager::openDeepLink(const QString& target, const QString& uri,
                              std::function<void(bool, const QString&)> callback) {
    const QString cmd = QStringLiteral("aa start -U %1").arg(shellQuote(uri));
    m_runner->runForTarget(target, {QStringLiteral("shell"), cmd}, 6000,
                           [cb = std::move(callback)](const HdcCommandResult& res) {
                               const QString out = (res.stdoutText() + res.stderrText()).trimmed();
                               if (cb) cb(res.success, out.isEmpty() ? res.errorString : out);
                           });
}

void HdcManager::startAbility(const QString& target, const QString& bundleName, const QString& abilityName,
                              std::function<void(bool, const QString&)> callback) {
    const QString cmd = QStringLiteral("aa start -b %1 -a %2").arg(shellQuote(bundleName), shellQuote(abilityName));
    m_runner->runForTarget(target, {QStringLiteral("shell"), cmd}, 6000,
                           [cb = std::move(callback)](const HdcCommandResult& res) {
                               const QString out = (res.stdoutText() + res.stderrText()).trimmed();
                               if (cb) cb(res.success, out.isEmpty() ? res.errorString : out);
                           });
}

void HdcManager::captureScreenshot(const QString& target, const QString& savePath,
                                   std::function<void(bool, const QString&)> callback) {
    const QString remotePath = QStringLiteral("/data/local/tmp/dl_screen_cap.jpeg");
    const QString capCmd = QStringLiteral(
        "rm -f %1; snapshot_display -f %1 2>/dev/null || uitest screenCap -p %1 2>/dev/null").arg(remotePath);

    m_runner->runForTarget(
        target, {QStringLiteral("shell"), capCmd}, 8000,
        [this, target, remotePath, savePath, cb = std::move(callback)](const HdcCommandResult& res) mutable {
            if (!res.success) {
                if (cb) cb(false, QStringLiteral("设备截屏失败: ") + res.errorString);
                return;
            }
            const QString tmpJpg = QDir::tempPath() + QStringLiteral("/dl_hm_cap_%1.jpeg").arg(QRandomGenerator::global()->generate());
            m_runner->runForTarget(
                target, {QStringLiteral("file"), QStringLiteral("recv"), remotePath, tmpJpg}, 8000,
                [tmpJpg, savePath, cb = std::move(cb)](const HdcCommandResult& recvRes) {
                    if (!recvRes.success || !QFile::exists(tmpJpg)) {
                        QFile::remove(tmpJpg);
                        if (cb) cb(false, QStringLiteral("拉取截屏失败: ") + recvRes.errorString);
                        return;
                    }
                    QImage img(tmpJpg);
                    QFile::remove(tmpJpg);
                    if (img.isNull() || !img.save(savePath, "PNG")) {
                        if (cb) cb(false, QStringLiteral("转换保存 PNG 截屏失败"));
                        return;
                    }
                    if (cb) cb(true, savePath);
                });
        });
}

void HdcManager::shellClick(const QString& target, int x, int y) {
    const QString cmd = QStringLiteral("uitest uiInput click %1 %2").arg(x).arg(y);
    m_runner->runForTarget(target, {QStringLiteral("shell"), cmd}, 4000, {});
}

void HdcManager::shellSwipe(const QString& target, int x1, int y1, int x2, int y2, int speed) {
    const QString cmd = QStringLiteral("uitest uiInput swipe %1 %2 %3 %4 %5").arg(x1).arg(y1).arg(x2).arg(y2).arg(speed);
    m_runner->runForTarget(target, {QStringLiteral("shell"), cmd}, 5000, {});
}

void HdcManager::shellKeyEvent(const QString& target, const QString& key) {
    const QString cmd = QStringLiteral("uitest uiInput keyEvent %1").arg(key);
    m_runner->runForTarget(target, {QStringLiteral("shell"), cmd}, 4000, {});
}

void HdcManager::shellInputText(const QString& target, const QString& text) {
    const QString cmd = QStringLiteral("uitest uiInput text %1").arg(shellQuote(text));
    m_runner->runForTarget(target, {QStringLiteral("shell"), cmd}, 4000, {});
}

QString HdcManager::shellQuote(const QString& s) {
    QString out = s;
    out.replace(QLatin1Char('\''), QStringLiteral("'\\''"));
    return QLatin1Char('\'') + out + QLatin1Char('\'');
}

} // namespace dl
