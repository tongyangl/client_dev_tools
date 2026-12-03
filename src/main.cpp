#include "core/AppConfig.h"
#include "core/BuildConfig.h"
#include "core/EnvironmentChecker.h"
#include "hdc/HdcMirrorSession.h"
#include "ios/IosMirrorSession.h"
#include "scrcpy/ScrcpySession.h"
#include "ui/EnvironmentCheckDialog.h"
#include "ui/MainWindow.h"
#include "ui/ThemeManager.h"
#include "ui/UpdateController.h"

#include <QApplication>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QImage>
#include <QTextStream>
#include <QTimer>

#include <iostream>

namespace {

int runCheckEnvCli() {
    const dl::EnvironmentReport report = dl::EnvironmentChecker::runCheck();
    for (const auto& item : report.items) {
        const char* tag = (item.status == dl::CheckStatus::Ok)
                              ? "[OK]"
                              : (item.status == dl::CheckStatus::Warning ? "[WARN]" : "[MISSING]");
        std::cout << tag << " " << item.id.toStdString()
                  << " (" << item.title.toStdString() << "): "
                  << item.detail.toStdString();
        if (!item.path.isEmpty()) {
            std::cout << " -> " << item.path.toStdString();
        }
        if (item.status != dl::CheckStatus::Ok && !item.installHint.isEmpty()) {
            std::cout << " | hint: " << item.installHint.toStdString();
        }
        std::cout << "\n";
    }
    return report.hasMissingRequired() ? 1 : 0;
}

int runSmokeMirrorCli(const QString& serial) {
    const auto report = dl::EnvironmentChecker::runCheck();
    if (report.adbPath.isEmpty() || report.scrcpyServerPath.isEmpty()) {
        std::cerr << "Missing adb or scrcpy-server\n";
        return 1;
    }

    dl::ScrcpySession session;
    session.setTools(report.adbPath, report.scrcpyServerPath, report.scrcpyVersion);
    session.setVideoConfig(1280, 8000000, 60);

    int frames = 0;
    QImage frame;
    QEventLoop loop;

    QObject::connect(&session, &dl::ScrcpySession::frameReady, &loop, [&]() {
        if (session.frameBuffer().consumeLatest(frame) && !frame.isNull()) {
            ++frames;
            std::cout << "Frame " << frames << ": " << frame.width() << "x" << frame.height()
                      << " format=" << frame.format() << "\n";
            if (frames >= 3) {
                loop.quit();
            }
        }
    });
    QObject::connect(&session, &dl::ScrcpySession::sessionError, &loop, [&](const QString& err) {
        std::cerr << "Scrcpy error: " << err.toStdString() << "\n";
        loop.quit();
    });

    QTimer::singleShot(8000, &loop, &QEventLoop::quit);
    session.start(serial);
    loop.exec();
    session.stop();
    return frames >= 3 ? 0 : 1;
}

int runSmokeHarmonyCli(const QString& target) {
    const auto report = dl::EnvironmentChecker::runCheck();
    if (report.hdcPath.isEmpty()) {
        std::cerr << "Missing hdc\n";
        return 1;
    }

    dl::HdcMirrorSession session;
    session.setHdcPath(report.hdcPath);

    int frames = 0;
    QImage frame;
    QEventLoop loop;

    QObject::connect(&session, &dl::HdcMirrorSession::frameReady, &loop, [&]() {
        if (session.frameBuffer().consumeLatest(frame) && !frame.isNull()) {
            ++frames;
        }
    });
    QObject::connect(&session, &dl::HdcMirrorSession::sessionError, &loop, [&](const QString& err) {
        std::cerr << "Harmony mirror error: " << err.toStdString() << "\n";
        loop.quit();
    });

    QTimer pollTimer;
    pollTimer.setInterval(20);
    QObject::connect(&pollTimer, &QTimer::timeout, &loop, [&]() {
        if (frames > 0 && session.isStreamingMode() && session.isControlReady()) {
            std::cout << "Harmony smoke OK: frames=" << frames
                      << " size=" << frame.width() << "x" << frame.height() << "\n";
            loop.quit();
        }
    });
    pollTimer.start();

    QTimer::singleShot(8000, &loop, &QEventLoop::quit);
    session.start(target);
    loop.exec();
    const bool ok = (frames > 0 && session.isStreamingMode() && session.isControlReady());
    session.stop();
    return ok ? 0 : 1;
}

int runSmokeIosSimCli(const QString& udid) {
    const auto report = dl::EnvironmentChecker::runCheck();
    dl::IosMirrorSession session;
    session.setSimctlPath(report.iosSimctlPath);

    int frames = 0;
    qint64 firstFrameMs = -1;
    bool swipesScheduled = false;
    QImage frame;
    QElapsedTimer elapsed;
    elapsed.start();
    QEventLoop loop;

    QObject::connect(&session, &dl::IosMirrorSession::frameReady, &loop, [&]() {
        if (session.frameBuffer().consumeLatest(frame) && !frame.isNull()) {
            ++frames;
            if (firstFrameMs < 0) firstFrameMs = elapsed.elapsed();
            if (!swipesScheduled && session.isSimulatorHidReady()) {
                swipesScheduled = true;
                QTimer::singleShot(120, &loop, [&]() {
                    session.sendSimulatorSwipeRatio(0.8, 0.5, 0.2, 0.5, 12);
                });
                QTimer::singleShot(900, &loop, [&]() {
                    session.sendSimulatorSwipeRatio(0.2, 0.5, 0.8, 0.5, 12);
                });
            }
        }
    });
    QObject::connect(&session, &dl::IosMirrorSession::sessionError, &loop, [&](const QString& err) {
        std::cerr << "iOS sim error: " << err.toStdString() << "\n";
        loop.quit();
    });

    QTimer::singleShot(2500, &loop, &QEventLoop::quit);
    session.startSimulator(udid);
    loop.exec();

    const double secs = std::max(0.001, elapsed.elapsed() / 1000.0);
    std::cout << "iOS Sim smoke: frames=" << frames
              << " firstFrameMs=" << firstFrameMs
              << " fps=" << (frames / secs)
              << " hidReady=" << (session.isSimulatorHidReady() ? "true" : "false") << "\n";
    const bool ok = (frames >= 3 && session.isSimulatorHidReady());
    session.stop();
    return ok ? 0 : 1;
}

} // namespace

int main(int argc, char* argv[]) {
    QApplication app(argc, argv);
    app.setApplicationName(QStringLiteral("DroidLens"));
    app.setApplicationVersion(QString::fromLatin1(dl::build::version));
    app.setOrganizationName(QStringLiteral("DroidLens"));

    dl::ThemeManager::instance().initialize();

    const QStringList args = app.arguments();
    if (args.contains(QStringLiteral("--check-env"))) {
        return runCheckEnvCli();
    }
    const int smokeMirrorIdx = args.indexOf(QStringLiteral("--smoke-mirror"));
    if (smokeMirrorIdx >= 0 && smokeMirrorIdx + 1 < args.size()) {
        return runSmokeMirrorCli(args.at(smokeMirrorIdx + 1));
    }
    const int smokeHarmonyIdx = args.indexOf(QStringLiteral("--smoke-harmony"));
    if (smokeHarmonyIdx >= 0 && smokeHarmonyIdx + 1 < args.size()) {
        return runSmokeHarmonyCli(args.at(smokeHarmonyIdx + 1));
    }
    const int smokeIosIdx = args.indexOf(QStringLiteral("--smoke-ios-sim"));
    if (smokeIosIdx >= 0 && smokeIosIdx + 1 < args.size()) {
        return runSmokeIosSimCli(args.at(smokeIosIdx + 1));
    }

    dl::EnvironmentReport report = dl::EnvironmentChecker::runCheck();
    if (!dl::AppConfig::instance().firstRunCheckCompleted() || report.hasMissingRequired()) {
        dl::EnvironmentCheckDialog dlg(report);
        if (dlg.exec() != QDialog::Accepted) {
            return 0;
        }
        report = dlg.latestReport();
    }

    dl::MainWindow window(report);
    dl::UpdateController updates(&window);
    window.show();
    updates.scheduleStartupCheck();

    return app.exec();
}
