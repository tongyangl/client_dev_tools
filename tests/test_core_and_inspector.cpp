#include "adb/AdbClient.h"
#include "adb/LogcatStreamer.h"
#include "core/CoordinateMapper.h"
#include "core/DeviceInfo.h"
#include "core/EnvironmentChecker.h"
#include "core/PlatformTypes.h"
#include "hdc/HarmonyStackParser.h"
#include "hdc/HarmonyUitestParser.h"
#include "hdc/HdcCommandRunner.h"
#include "hdc/HdcManager.h"
#include "hdc/HdcMirrorSession.h"
#include "hdc/HilogStreamer.h"
#include "inspector/ActivityStackParser.h"
#include "inspector/CodeLocatorParser.h"
#include "inspector/DumpsysViewParser.h"
#include "inspector/UiAutomatorParser.h"
#include "inspector/ViewTreeArena.h"
#include "ios/IosDeviceManager.h"
#include "ios/IosMirrorSession.h"
#include "ios/IosSimulatorBridge.h"
#include "ios/IosSyslogStreamer.h"
#include "ios/IosTouchController.h"
#include "ios/LookinProtocol.h"
#include "ios/UsbmuxClient.h"
#include "scrcpy/ScrcpyProtocol.h"

#include <QDir>
#include <QFile>
#include <QImage>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QtEndian>
#include <QtTest/QtTest>

#include <mutex>
#include <vector>
#include <zlib.h>

using namespace dl;

namespace {

QByteArray gzipCompress(const QByteArray& input) {
    z_stream strm{};
    if (deflateInit2(&strm, Z_DEFAULT_COMPRESSION, Z_DEFLATED, 16 + MAX_WBITS, 8, Z_DEFAULT_STRATEGY) != Z_OK) {
        return {};
    }
    strm.next_in = reinterpret_cast<Bytef*>(const_cast<char*>(input.constData()));
    strm.avail_in = static_cast<uInt>(input.size());

    QByteArray out;
    char buf[4096];
    int ret = Z_OK;
    while (ret == Z_OK) {
        strm.next_out = reinterpret_cast<Bytef*>(buf);
        strm.avail_out = sizeof(buf);
        ret = deflate(&strm, Z_FINISH);
        const size_t have = sizeof(buf) - strm.avail_out;
        if (have > 0) out.append(buf, static_cast<qsizetype>(have));
    }
    deflateEnd(&strm);
    return ret == Z_STREAM_END ? out : QByteArray();
}

} // namespace

class CoreAndInspectorTests : public QObject {
    Q_OBJECT

private slots:
    void testIosSimulatorMirrorReadsFileAndRetries();
    void testIosSimulatorMirrorReportsToolLaunchFailure();
    void testIosDragRespondsBeforeReleaseAndCoalesces();
    void testIosDragReversalAndCancellationDoNotTap();
    void testIosFullGestureModeAndClick();
    void testIosWheelAccumulatesWithoutBacklogOrReversalTap();
    void testHdcFailedToStartCompletesRequest();
    void testCoordinateMapperPortraitAndRotation();
    void testUiAutomatorXmlParseAndHitTest();
    void testCodeLocatorJsonParse();
    void testScrcpyProtocolEncodingAndPacketHeader();
    void testEnvironmentCheckerDetectsLocalTools();
    void testLogcatThreadtimeParser();
    void testScrcpyClipboardProtocolRoundTrip();
    void testActivityStackFragmentAndWindowParser();
    void testAdbDaemonErrorDetectionAndSummary();
    void testInspectorBroadcastDataAndRemoteFileScript();
    void testDumpsysViewHierarchyFallbackParser();
    void testPlatformCapabilitiesAndDeviceInfo();
    void testHarmonyUitestAndHidumperElementParser();
    void testHarmonyStackHilogAndHdcParsers();
    void testHarmonyCaptureStopReplyWithPendingFrames();
    void testIosDevicectlSimctlAndUsbmuxParsers();
    void testIosLookinProtocolRoundTripAndSyslogParser();
};

// 1. Fake simctl fails once, retries and delivers valid RGB32 frame
void CoreAndInspectorTests::testIosSimulatorMirrorReadsFileAndRetries() {
        QTemporaryDir tmpDir;
        QVERIFY(tmpDir.isValid());

        // Write a real 16x16 JPEG sample
        QImage sample(16, 16, QImage::Format_RGB32);
        sample.fill(QColor(0x22, 0x88, 0xCC));
        const QString jpegPath = tmpDir.path() + QStringLiteral("/sample.jpg");
        QVERIFY(sample.save(jpegPath, "JPEG", 95));

        const QString counterPath = tmpDir.path() + QStringLiteral("/count.txt");
        const QString fakeSimctl = tmpDir.path() + QStringLiteral("/fake_simctl.sh");
        QFile f(fakeSimctl);
        QVERIFY(f.open(QIODevice::WriteOnly));
        const QString script = QStringLiteral(
            "#!/bin/sh\n"
            "out=\"$5\"\n"
            "if [ ! -f '%1' ]; then\n"
            "  echo 1 > '%1'\n"
            "  exit 1\n"
            "fi\n"
            "cp '%2' \"$out\"\n"
            "exit 0\n").arg(counterPath, jpegPath);
        f.write(script.toUtf8());
        f.close();
        QVERIFY(QFile::setPermissions(fakeSimctl, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner));

        IosMirrorSession session;
        session.setPreferSimulatorBridge(false);
        session.setSimctlPath(fakeSimctl);

        QSignalSpy frameSpy(&session, &IosMirrorSession::frameReady);
        session.startSimulator(QStringLiteral("TEST-SIM-UDID"));
        QTRY_VERIFY_WITH_TIMEOUT(frameSpy.count() >= 1, 3000);

        QImage frame;
        QVERIFY(session.frameBuffer().consumeLatest(frame));
        QCOMPARE(frame.format(), QImage::Format_RGB32);
        QCOMPARE(frame.size(), QSize(16, 16));
        const QColor px = frame.pixelColor(8, 8);
        QVERIFY(qAbs(px.red() - 0x22) < 20);
        QVERIFY(qAbs(px.green() - 0x88) < 20);
        QVERIFY(qAbs(px.blue() - 0xCC) < 20);

        session.stop();
    }

    // 2. Missing simctl reports actionable launch error
void CoreAndInspectorTests::testIosSimulatorMirrorReportsToolLaunchFailure() {
        IosMirrorSession session;
        session.setPreferSimulatorBridge(false);
        session.setSimctlPath(QStringLiteral("/nonexistent/path/to/simctl_missing"));

        QSignalSpy errSpy(&session, &IosMirrorSession::sessionError);
        session.startSimulator(QStringLiteral("TEST-SIM-UDID"));
        QTRY_VERIFY_WITH_TIMEOUT(errSpy.count() >= 1, 2000);
        const QString msg = errSpy.first().first().toString();
        QVERIFY(msg.contains(QStringLiteral("simctl")));
        session.stop();
    }

    // 3. Segmented WDA drag responds before release and coalesces backlog
void CoreAndInspectorTests::testIosDragRespondsBeforeReleaseAndCoalesces() {
        IosTouchController ctrl;
        ctrl.setSegmentedDragging(true);
        ctrl.setScreenPointsForTest(QSize(390, 844));

        std::mutex mtx;
        std::vector<IosTouchController::GestureCommand> seen;
        ctrl.setTransportHook([&](const IosTouchController::GestureCommand& cmd) {
            if (cmd.kind != IosTouchController::GestureCommand::Kind::Prepare) {
                QThread::msleep(20);
                std::lock_guard<std::mutex> lock(mtx);
                seen.push_back(cmd);
            }
            return IosTouchController::TransportResult{true, QSize(390, 844), QStringLiteral("sid-1"), {}};
        });

        ctrl.setDevice(QStringLiteral("IOS-UDID-1"), QSize(780, 1688));
        QTest::qWait(40);

        ctrl.handlePointerDown(QPoint(200, 1200));
        ctrl.handlePointerMove(QPoint(200, 900));
        QTest::qWait(110); // > 80ms segment interval: must emit BEFORE pointerUp
        ctrl.handlePointerMove(QPoint(200, 600));
        QTest::qWait(110);

        {
            std::lock_guard<std::mutex> lock(mtx);
            QVERIFY(!seen.empty());
            QCOMPARE(seen.front().kind, IosTouchController::GestureCommand::Kind::DragSegment);
        }

        ctrl.handlePointerUp(QPoint(200, 500));
        QTest::qWait(120);
        {
            std::lock_guard<std::mutex> lock(mtx);
            for (const auto& c : seen) {
                QVERIFY(c.kind != IosTouchController::GestureCommand::Kind::Tap);
            }
        }
    }

    // 4. Drag reversal to origin, cancel, and rotation never degenerate into accidental tap
void CoreAndInspectorTests::testIosDragReversalAndCancellationDoNotTap() {
        IosTouchController ctrl;
        ctrl.setSegmentedDragging(false);
        ctrl.setScreenPointsForTest(QSize(390, 844));

        std::mutex mtx;
        std::vector<IosTouchController::GestureCommand> seen;
        ctrl.setTransportHook([&](const IosTouchController::GestureCommand& cmd) {
            if (cmd.kind != IosTouchController::GestureCommand::Kind::Prepare) {
                std::lock_guard<std::mutex> lock(mtx);
                seen.push_back(cmd);
            }
            return IosTouchController::TransportResult{true, QSize(390, 844), QStringLiteral("sid-1"), {}};
        });

        ctrl.setDevice(QStringLiteral("IOS-UDID-2"), QSize(780, 1688));
        QTest::qWait(30);

        // Reversal back to exact origin
        ctrl.handlePointerDown(QPoint(300, 800));
        ctrl.handlePointerMove(QPoint(300, 500));
        ctrl.handlePointerUp(QPoint(300, 800));

        // Cancel during drag
        ctrl.handlePointerDown(QPoint(300, 800));
        ctrl.handlePointerMove(QPoint(300, 600));
        ctrl.handlePointerCancel();
        ctrl.handlePointerUp(QPoint(300, 600));

        // Rotation cancels active pointer
        ctrl.handlePointerDown(QPoint(300, 800));
        ctrl.setVideoPixelSize(QSize(1688, 780));
        ctrl.handlePointerUp(QPoint(300, 800));

        QTest::qWait(80);
        std::lock_guard<std::mutex> lock(mtx);
        QVERIFY(seen.empty());
    }

    // 5. Full gesture mode sends single discrete swipe on release + small move sends tap
void CoreAndInspectorTests::testIosFullGestureModeAndClick() {
        IosTouchController ctrl;
        ctrl.setSegmentedDragging(false);
        ctrl.setScreenPointsForTest(QSize(390, 844));

        std::mutex mtx;
        std::vector<IosTouchController::GestureCommand> seen;
        ctrl.setTransportHook([&](const IosTouchController::GestureCommand& cmd) {
            if (cmd.kind != IosTouchController::GestureCommand::Kind::Prepare) {
                std::lock_guard<std::mutex> lock(mtx);
                seen.push_back(cmd);
            }
            return IosTouchController::TransportResult{true, QSize(390, 844), QStringLiteral("sid-1"), {}};
        });

        ctrl.setDevice(QStringLiteral("IOS-UDID-3"), QSize(780, 1688));
        QTest::qWait(30);

        // Small jitter -> Tap
        ctrl.handlePointerDown(QPoint(100, 200));
        ctrl.handlePointerMove(QPoint(101, 201));
        ctrl.handlePointerUp(QPoint(102, 201));

        // Large drag -> Discrete swipe
        ctrl.handlePointerDown(QPoint(200, 1000));
        ctrl.handlePointerMove(QPoint(200, 400));
        ctrl.handlePointerUp(QPoint(200, 300));

        QTRY_VERIFY_WITH_TIMEOUT(([&]() {
            std::lock_guard<std::mutex> lock(mtx);
            return seen.size() == 2;
        }()), 1000);

        std::lock_guard<std::mutex> lock(mtx);
        QCOMPARE(seen[0].kind, IosTouchController::GestureCommand::Kind::Tap);
        QCOMPARE(seen[1].kind, IosTouchController::GestureCommand::Kind::Discrete);
    }

    // 6. Wheel coalesces without backlog, cancels on reversal, preserves order with click, clears on device switch
void CoreAndInspectorTests::testIosWheelAccumulatesWithoutBacklogOrReversalTap() {
        IosTouchController ctrl;
        ctrl.setScreenPointsForTest(QSize(390, 844));

        std::mutex mtx;
        std::vector<IosTouchController::GestureCommand> seen;
        ctrl.setTransportHook([&](const IosTouchController::GestureCommand& cmd) {
            if (cmd.kind != IosTouchController::GestureCommand::Kind::Prepare) {
                QThread::msleep(45);
                std::lock_guard<std::mutex> lock(mtx);
                seen.push_back(cmd);
            }
            return IosTouchController::TransportResult{true, QSize(390, 844), QStringLiteral("sid-1"), {}};
        });

        ctrl.setDevice(QStringLiteral("IOS-UDID-4"), QSize(780, 1688));
        QTest::qWait(30);

        // First wheel occupies worker; subsequent two cancel each other out in queue
        ctrl.handleWheel(QPoint(390, 844), 0.0, 0.2);
        ctrl.handleWheel(QPoint(390, 844), 0.0, 0.25);
        ctrl.handleWheel(QPoint(390, 844), 0.0, -0.25);
        // Followed by a click -> must remain ordered and never be dropped
        ctrl.handlePointerDown(QPoint(100, 100));
        ctrl.handlePointerUp(QPoint(100, 100));

        QTRY_VERIFY_WITH_TIMEOUT(([&]() {
            std::lock_guard<std::mutex> lock(mtx);
            return seen.size() >= 2;
        }()), 1000);

        {
            std::lock_guard<std::mutex> lock(mtx);
            QCOMPARE(seen[0].kind, IosTouchController::GestureCommand::Kind::Wheel);
            QCOMPARE(seen.back().kind, IosTouchController::GestureCommand::Kind::Tap);
        }

        // Clear device clears queued work
        ctrl.clearDevice();
        QCOMPARE(ctrl.screenPoints(), QSize());
    }

    // 7. Missing hdc completes callback instead of hanging
void CoreAndInspectorTests::testHdcFailedToStartCompletesRequest() {
        HdcCommandRunner runner;
        runner.setHdcPath(QStringLiteral("/nonexistent/path/to/hdc_missing"));
        bool called = false;
        HdcCommandResult captured;
        runner.runAsync({QStringLiteral("list"), QStringLiteral("targets")}, 2000,
                        [&](const HdcCommandResult& res) {
                            called = true;
                            captured = res;
                        });
        QTRY_VERIFY_WITH_TIMEOUT(called, 2000);
        QVERIFY(!captured.success);
        QVERIFY(captured.failedToStart);
    }

    // 8. CoordinateMapper portrait round-trip, landscape transpose, and dp conversion
void CoreAndInspectorTests::testCoordinateMapperPortraitAndRotation() {
        CoordinateMapper m;
        m.setWidgetSize(QSize(500, 900));
        m.setDeviceSize(QSize(1080, 2400));
        m.setVideoSize(QSize(540, 1200));
        m.setDensityDpi(480); // 3.0x

        QCOMPARE(m.effectiveDeviceSize(), QSize(1080, 2400));
        QCOMPARE(m.pxToDpRounded(300), 100);

        const QPointF wCenter = m.deviceToWidget(QPoint(540, 1200));
        const QPoint back = m.widgetToDevice(wCenter);
        QVERIFY(qAbs(back.x() - 540) <= 2);
        QVERIFY(qAbs(back.y() - 1200) <= 2);

        // Outside displayRect returns (-1,-1) for widgetToDevice, but clamped valid for widgetToVideo
        QCOMPARE(m.widgetToDevice(QPointF(1, 1)), QPoint(-1, -1));
        QCOMPARE(m.widgetToVideo(QPointF(-50, -50)), QPoint(0, 0));

        // Landscape video auto-transposes portrait deviceSize
        m.setVideoSize(QSize(1200, 540));
        QCOMPARE(m.effectiveDeviceSize(), QSize(2400, 1080));
    }

    // 9. UIAutomator XML parse (with dirty prefix), hit-test smallest area, search & locators
void CoreAndInspectorTests::testUiAutomatorXmlParseAndHitTest() {
        const QByteArray dirtyXml =
            "UI hierchary dumped to: /dev/tty\n"
            "<?xml version='1.0' encoding='UTF-8' standalone='yes' ?>"
            "<hierarchy rotation=\"0\">"
            "  <node index=\"0\" text=\"\" resource-id=\"\" class=\"android.widget.FrameLayout\" package=\"com.demo\" bounds=\"[0,0][1080,2400]\" clickable=\"false\" enabled=\"true\">"
            "    <node index=\"0\" text=\"提交\" resource-id=\"com.demo:id/btn_submit\" class=\"android.widget.Button\" package=\"com.demo\" bounds=\"[100,200][400,320]\" clickable=\"true\" enabled=\"true\" />"
            "  </node>"
            "</hierarchy>\ntrailing noise";

        ViewTreeArena arena;
        QString err;
        QVERIFY2(UiAutomatorParser::parse(dirtyXml, arena, &err), qPrintable(err));
        QCOMPARE(arena.nodeCount(), size_t(2));
        QCOMPARE(arena.packageName(), QStringLiteral("com.demo"));

        // Point inside button hits smaller button over outer FrameLayout
        const uint32_t hit = arena.hitTest(QPoint(200, 250));
        QCOMPARE(hit, uint32_t(1));
        QCOMPARE(arena.generateUiAutomatorLocator(hit), QStringLiteral("By.res(\"com.demo:id/btn_submit\")"));
        QCOMPARE(arena.generateEspressoLocator(hit), QStringLiteral("onView(withId(R.id.btn_submit))"));

        const auto found = arena.search(QStringLiteral("提交"), ViewCategory::Button, true, true);
        QCOMPARE(found.size(), 1);
        QCOMPARE(found.first(), uint32_t(1));
    }

    // 10. CodeLocator JSON parse (short keys, relative bounds+scroll, GONE propagation, edit JSON)
void CoreAndInspectorTests::testCodeLocatorJsonParse() {
        const QByteArray rawJson = R"({
            "bd": "com.example.shop",
            "bq": 1080,
            "br": 2400,
            "b7": {
                "ag": "com.example.shop.HomeActivity",
                "cj": [{
                    "ag": "android.widget.FrameLayout",
                    "af": "1a2b3c4d",
                    "d": 0, "f": 0, "e": 1080, "g": 2400,
                    "h": 0, "i": 100,
                    "ab": "V",
                    "a": [
                        {
                            "ac": "com.example.shop:id/title",
                            "ag": "android.widget.TextView",
                            "aq": "Hello",
                            "aa": 1,
                            "af": "abcdef01",
                            "d": 20, "f": 200, "e": 320, "g": 260,
                            "ab": "V",
                            "a1": true
                        },
                        {
                            "ag": "android.widget.LinearLayout",
                            "d": 0, "f": 300, "e": 500, "g": 500,
                            "ab": "G",
                            "a": [{
                                "ag": "android.widget.TextView",
                                "aq": "HiddenChild",
                                "d": 10, "f": 10, "e": 100, "g": 60,
                                "ab": "V"
                            }]
                        }
                    ]
                }]
            }
        })";

        // Test URL-safe Base64 + GZIP decode path
        const QByteArray gz = gzipCompress(rawJson);
        QVERIFY(!gz.isEmpty());
        const QByteArray b64Url = gz.toBase64(QByteArray::Base64UrlEncoding | QByteArray::OmitTrailingEquals);

        ViewTreeArena arena;
        QString err;
        QVERIFY2(CodeLocatorParser::parse(b64Url, arena, &err), qPrintable(err));
        QCOMPARE(arena.packageName(), QStringLiteral("com.example.shop"));
        QCOMPARE(arena.activityName(), QStringLiteral("com.example.shop.HomeActivity"));
        QCOMPARE(arena.nodeCount(), size_t(4));

        // Child of scrolled FrameLayout (scrollY=100): relTop=200 -> absTop=100
        const UiNode* title = arena.node(1);
        QVERIFY(title != nullptr);
        QCOMPARE(title->bounds.top(), 100);
        QCOMPARE(title->bounds.left(), 20);
        QVERIFY(title->isVisible());

        // Child of GONE LinearLayout must inherit invisible
        const UiNode* hiddenChild = arena.node(3);
        QVERIFY(hiddenChild != nullptr);
        QVERIFY(!hiddenChild->isVisible());

        // Edit command JSON validation
        const QString editJson = CodeLocatorParser::buildChangeViewCommandJson(
            QStringLiteral("abcdef01"), {{QStringLiteral("T"), QStringLiteral("NewText")}}, &err);
        QVERIFY2(!editJson.isEmpty(), qPrintable(err));
        QVERIFY(editJson.contains(QStringLiteral("codeLocator_change_view")));
        QVERIFY(editJson.contains(QStringLiteral("NewText")));
    }

    // 11. Scrcpy control packet encoding & v4/v3 12-byte video packet headers
void CoreAndInspectorTests::testScrcpyProtocolEncodingAndPacketHeader() {
        QCOMPARE(ScrcpyProtocol::encodeTouchEvent(0, 1, 100, 200, 1080, 2400).size(), 32);
        QCOMPARE(ScrcpyProtocol::encodeKeyEvent(0, 4).size(), 14);
        QCOMPARE(ScrcpyProtocol::encodeScrollEvent(100, 200, 1080, 2400, 0.5, -1.0).size(), 21);

        // v4 resolution meta packet (bit 63 set)
        uint8_t v4Meta[12]{};
        const uint64_t w1 = (1ULL << 63) | 1080ULL;
        const uint32_t w2 = 2400U;
        const uint64_t w1be = qToBigEndian(w1);
        const uint32_t w2be = qToBigEndian(w2);
        std::memcpy(v4Meta, &w1be, 8);
        std::memcpy(v4Meta + 8, &w2be, 4);
        const auto h4 = ScrcpyProtocol::parseVideoPacketHeader(v4Meta, 4);
        QVERIFY(h4.isResolutionMeta);
        QCOMPARE(h4.metaWidth, 1080U);
        QCOMPARE(h4.metaHeight, 2400U);
        QCOMPARE(h4.size, 0U);

        // v3 config packet (bit 63 set = config)
        uint8_t v3Cfg[12]{};
        const uint64_t c1be = qToBigEndian(1ULL << 63);
        const uint32_t c2be = qToBigEndian(42U);
        std::memcpy(v3Cfg, &c1be, 8);
        std::memcpy(v3Cfg + 8, &c2be, 4);
        const auto h3 = ScrcpyProtocol::parseVideoPacketHeader(v3Cfg, 3);
        QVERIFY(!h3.isResolutionMeta);
        QVERIFY(h3.isConfig);
        QCOMPARE(h3.size, 42U);
    }

    // 12. EnvironmentChecker probes local macOS tools
void CoreAndInspectorTests::testEnvironmentCheckerDetectsLocalTools() {
        const EnvironmentReport rep = EnvironmentChecker::runCheck();
        QCOMPARE(rep.items.size(), 6);
        QVERIFY(rep.ffmpegHwAvailable);
    }

    // 13. Logcat threadtime parser, level weights, and fallback raw lines
void CoreAndInspectorTests::testLogcatThreadtimeParser() {
        const LogEntry e = LogcatStreamer::parseThreadtimeLine(
            QStringLiteral("12-04 03:12:34.567  1234  5678 E MyTag   : Boom occurred"));
        QCOMPARE(e.timestamp, QStringLiteral("12-04 03:12:34.567"));
        QCOMPARE(e.pid, QStringLiteral("1234"));
        QCOMPARE(e.tid, QStringLiteral("5678"));
        QCOMPARE(e.level, QLatin1Char('E'));
        QCOMPARE(e.tag, QStringLiteral("MyTag"));
        QCOMPARE(e.message, QStringLiteral("Boom occurred"));
        QVERIFY(LogcatStreamer::levelWeight(QLatin1Char('E')) > LogcatStreamer::levelWeight(QLatin1Char('W')));

        const LogEntry raw = LogcatStreamer::parseThreadtimeLine(QStringLiteral("--------- beginning of main"));
        QCOMPARE(raw.level, QLatin1Char('I'));
        QCOMPARE(raw.message, QStringLiteral("--------- beginning of main"));
    }

    // 14. Scrcpy clipboard protocol round-trip & partial-packet / UhidOutput parsing
void CoreAndInspectorTests::testScrcpyClipboardProtocolRoundTrip() {
        const QByteArray getPkt = ScrcpyProtocol::encodeGetClipboard(ScrcpyCopyKey::Copy);
        QCOMPARE(getPkt.size(), 2);
        QCOMPARE(static_cast<uint8_t>(getPkt[0]), uint8_t(8));
        QCOMPARE(static_cast<uint8_t>(getPkt[1]), uint8_t(1));

        const QByteArray setPkt = ScrcpyProtocol::encodeSetClipboard(99, QStringLiteral("你好DroidLens"), true);
        QCOMPARE(static_cast<uint8_t>(setPkt[0]), uint8_t(9));
        QCOMPARE(static_cast<uint8_t>(setPkt[9]), uint8_t(1));

        // Build stream with Clipboard(0) + UhidOutput(2) + AckClipboard(1) + partial Clipboard(0)
        QByteArray stream;
        // Msg 1: Clipboard "abc"
        stream.append('\x00');
        uint32_t len3 = qToBigEndian(3U);
        stream.append(reinterpret_cast<const char*>(&len3), 4);
        stream.append("abc");
        // Msg 2: UhidOutput id=1 size=2 payload="xy"
        stream.append('\x02');
        uint16_t id1 = qToBigEndian(uint16_t(1));
        uint16_t sz2 = qToBigEndian(uint16_t(2));
        stream.append(reinterpret_cast<const char*>(&id1), 2);
        stream.append(reinterpret_cast<const char*>(&sz2), 2);
        stream.append("xy");
        // Msg 3: AckClipboard seq=99
        stream.append('\x01');
        uint64_t seq99 = qToBigEndian(uint64_t(99));
        stream.append(reinterpret_cast<const char*>(&seq99), 8);
        // Partial Msg 4: Clipboard header claiming 10 bytes, only 2 present
        stream.append('\x00');
        uint32_t len10 = qToBigEndian(10U);
        stream.append(reinterpret_cast<const char*>(&len10), 4);
        stream.append("hi");

        QVector<ScrcpyDeviceMessage> msgs;
        QString err;
        QVERIFY2(ScrcpyProtocol::parseDeviceMessages(stream, msgs, &err), qPrintable(err));
        QCOMPARE(msgs.size(), 2);
        QCOMPARE(msgs[0].type, ScrcpyDeviceMessage::Type::Clipboard);
        QCOMPARE(msgs[0].clipboardText, QStringLiteral("abc"));
        QCOMPARE(msgs[1].type, ScrcpyDeviceMessage::Type::AckClipboard);
        QCOMPARE(msgs[1].ackSequence, uint64_t(99));
        QCOMPARE(stream.size(), 7); // Partial frame preserved
    }

    // 15. Combined dumpsys Task / Fragment / Window parser
void CoreAndInspectorTests::testActivityStackFragmentAndWindowParser() {
        const QString dump = QStringLiteral(
            "===DL_SECTION_ACTIVITIES===\n"
            "  topResumedActivity=ActivityRecord{123 u0 com.demo/.MainActivity t42}\n"
            "  Task{abc #42 A=1000:com.demo visible=true}\n"
            "    * Hist #0: ActivityRecord{123 u0 com.demo/.MainActivity t42}\n"
            "      launchMode=2 state=RESUMED act=android.intent.action.MAIN (has extras)\n"
            "===DL_SECTION_TOP===\n"
            "  Active Fragments:\n"
            "    #0: HomeFragment{aa11} (tag=home)\n"
            "      mState=7 mAdded=true mContainerId=0x7f080001\n"
            "      Child FragmentManager:\n"
            "        Active Fragments:\n"
            "          #0: FeedFragment{bb22}\n"
            "            mState=7 mTag=feed\n"
            "===DL_SECTION_WINDOWS===\n"
            "  mCurrentFocus=Window{999 u0 com.demo/com.demo.MainActivity}\n"
            "  Window #1 Window{999 u0 com.demo/com.demo.MainActivity}:\n"
            "    package=com.demo ty=BASE_APPLICATION(1) mDrawState=HAS_DRAWN\n"
            "    mFrame=[0,0][1080,2400]\n"
            "  Window #2 Window{888 u0 PopupWindow:deadbeef}:\n"
            "    package=com.demo ty=APPLICATION_SUB_PANEL(1002) mDrawState=HAS_DRAWN\n");

        const PageStackSnapshot snap = ActivityStackParser::parseCombinedDump(dump);
        QCOMPARE(snap.tasks.size(), 1);
        QCOMPARE(snap.tasks[0].taskId, 42);
        QCOMPARE(snap.tasks[0].activities.size(), 1);
        QCOMPARE(snap.tasks[0].activities[0].launchMode, QStringLiteral("singleTask"));
        QVERIFY(snap.tasks[0].activities[0].hasExtras);
        QCOMPARE(snap.fragments.size(), 1);
        QCOMPARE(snap.fragments[0].className, QStringLiteral("HomeFragment"));
        QCOMPARE(snap.fragments[0].children.size(), 1);
        QCOMPARE(snap.fragments[0].children[0].className, QStringLiteral("FeedFragment"));
        QCOMPARE(snap.windows.size(), 2);
        QVERIFY(snap.windows[0].isFocused);
        QVERIFY(snap.windows[1].isPopupOrDialog);
    }

    // 16. ADB 5037 daemon error detection and summary
void CoreAndInspectorTests::testAdbDaemonErrorDetectionAndSummary() {
        QVERIFY(EnvironmentChecker::isAdbDaemonError(QStringLiteral("adb server didn't ack\n* failed to start daemon")));
        QVERIFY(EnvironmentChecker::isAdbDaemonError(QStringLiteral("cannot bind 'tcp:5037': Address already in use")));
        QVERIFY(!EnvironmentChecker::isAdbDaemonError(QStringLiteral("Failure [INSTALL_FAILED_VERSION_DOWNGRADE]")));
        const QString sum = EnvironmentChecker::summarizeAdbError(QStringLiteral("smartsocket protocol fault"));
        QVERIFY(sum.contains(QStringLiteral("5037")));
    }

    // 17. CodeLocator broadcast data extraction and MediaStore duplicate file script
void CoreAndInspectorTests::testInspectorBroadcastDataAndRemoteFileScript() {
        const auto fpRes = CodeLocatorParser::extractBroadcastData(
            QStringLiteral("Broadcasting: Intent...\nBroadcast completed: result=0, data=\"{\\\"code\\\":0,\\\"data\\\":\\\"FP:/sdcard/Download/codeLocator_result.txt\\\"}\""));
        QVERIFY(fpRes.ok);
        QVERIFY(fpRes.isFilePath);
        QCOMPARE(fpRes.filePath, QStringLiteral("/sdcard/Download/codeLocator_result.txt"));

        const auto inlineRes = CodeLocatorParser::extractBroadcastData(
            QStringLiteral("Broadcast completed: result=0, data=\"H4sIAAAAAAAA\""));
        QVERIFY(inlineRes.ok);
        QVERIFY(!inlineRes.isFilePath);
        QCOMPARE(inlineRes.inlinePayload, QByteArray("H4sIAAAAAAAA"));

        const QString script = CodeLocatorParser::buildRemoteFileReadScript(
            QStringLiteral("/sdcard/Download/codeLocator_result.txt"));
        QVERIFY(script.contains(QStringLiteral("codeLocator_result (")));
        QVERIFY(script.contains(QStringLiteral("ls -1t")));
        QVERIFY(script.contains(QStringLiteral("DL_FILE_NOT_FOUND")));
    }

    // 18. Dumpsys View Hierarchy fallback parser (scoring, coordinate accumulation, GONE propagation)
void CoreAndInspectorTests::testDumpsysViewHierarchyFallbackParser() {
        const QString dump = QStringLiteral(
            "ACTIVITY com.other/.OldActivity 111 pid=100\n"
            "  mResumed=false\n"
            "  View Hierarchy:\n"
            "    DecorView{aaa V.E...... ... 0,0-1080,2400}\n"
            "ACTIVITY com.target/.MainActivity 222 pid=200\n"
            "  mResumed=true\n"
            "  View Hierarchy:\n"
            "    DecorView{bbb V.E...... ... 0,0-1080,2400}\n"
            "      LinearLayout{ccc V.E...... ... 40,100-540,600 #7f080001 app:id/root}\n"
            "        TextView{ddd V.E...C.. ... 10,20-210,120 #7f080002 app:id/btn alpha=0.8}\n"
            "      FrameLayout{eee G.E...... ... 0,600-500,800}\n"
            "        ImageView{fff V.E...... ... 10,10-100,100}\n");

        ViewTreeArena arena;
        QString err;
        QVERIFY2(DumpsysViewParser::parse(dump, QStringLiteral("com.target"), arena, &err), qPrintable(err));
        QCOMPARE(arena.packageName(), QStringLiteral("com.target"));
        QCOMPARE(arena.nodeCount(), size_t(5));

        const UiNode* btn = arena.node(2);
        QVERIFY(btn != nullptr);
        QCOMPARE(btn->shortId, QStringLiteral("btn"));
        QCOMPARE(btn->bounds.left(), 50);
        QCOMPARE(btn->bounds.top(), 120);
        QVERIFY(btn->isClickable());
        QVERIFY(btn->isVisible());

        // Child under GONE FrameLayout must be invisible
        const UiNode* img = arena.node(4);
        QVERIFY(img != nullptr);
        QVERIFY(!img->isVisible());
    }

    // 19. Cross-platform capability matrix & DeviceInfo uniqueKey/badge
void CoreAndInspectorTests::testPlatformCapabilitiesAndDeviceInfo() {
        const auto aCap = PlatformCapabilities::forPlatform(DevicePlatform::Android);
        const auto hCap = PlatformCapabilities::forPlatform(DevicePlatform::HarmonyNext);
        const auto iCap = PlatformCapabilities::forPlatform(DevicePlatform::iOS);

        QCOMPARE(aCap.densityUnit, QStringLiteral("dp"));
        QCOMPARE(hCap.densityUnit, QStringLiteral("vp"));
        QCOMPARE(iCap.densityUnit, QStringLiteral("pt"));
        QVERIFY(aCap.supportsBidirectionalClipboard);
        QVERIFY(!hCap.supportsBidirectionalClipboard);
        QVERIFY(iCap.supportsRuntimeViewEdit);
        QVERIFY(!hCap.supportsRuntimeViewEdit);

        DeviceInfo d;
        d.platform = DevicePlatform::iOS;
        d.serial = QStringLiteral("SIM-123");
        d.isSimulator = true;
        QCOMPARE(d.uniqueKey(), QStringLiteral("ios:SIM-123"));
        QCOMPARE(d.platformBadge(), QStringLiteral("iOS Sim"));
    }

    // 20. HarmonyOS UITest JSON + Hidumper ArkUI Element + Hypium locators
void CoreAndInspectorTests::testHarmonyUitestAndHidumperElementParser() {
        const QByteArray uitestJson = R"({
            "attributes": {
                "type": "Column",
                "bundleName": "com.ohos.demo",
                "pagePath": "pages/Index",
                "bounds": "[0,0][1260,2720]",
                "visible": "true"
            },
            "children": [{
                "attributes": {
                    "id": "pay_btn",
                    "type": "Button",
                    "text": "立即支付",
                    "bounds": "[100,400][500,520]",
                    "clickable": "true",
                    "visible": "true"
                },
                "children": []
            }]
        })";

        ViewTreeArena arena;
        QString err;
        QVERIFY2(HarmonyUitestParser::parseUitestJson(uitestJson, arena, &err), qPrintable(err));
        QCOMPARE(arena.nodeCount(), size_t(2));
        QCOMPARE(arena.packageName(), QStringLiteral("com.ohos.demo"));
        QCOMPARE(arena.generateHypiumOnLocator(1), QStringLiteral("ON.id('pay_btn')"));
        QCOMPARE(arena.generateHypiumByLocator(1), QStringLiteral("BY.key('pay_btn')"));

        const QString hidumperText = QStringLiteral(
            "|-> Column FrameRect:RectT(0, 0)-[1260 x 2720] Visible:true\n"
            "  |-> Text InspectorId:\"hdr\" Content:\"鸿蒙\" FrameRect:RectT(20, 40)-[200 x 60] FontColor:#FF112233 Visible:true\n");
        ViewTreeArena arkArena;
        QVERIFY2(HarmonyUitestParser::parseHidumperElement(hidumperText, arkArena, &err), qPrintable(err));
        QCOMPARE(arkArena.nodeCount(), size_t(2));
        QCOMPARE(arkArena.node(1)->text, QStringLiteral("鸿蒙"));
        QCOMPARE(arkArena.node(1)->textColor, QStringLiteral("#FF112233"));
        QCOMPARE(arkArena.node(1)->bounds.topLeft(), QPoint(20, 40));
    }

    // 21. HarmonyOS stack, HiLog, targets, display metrics, and 8012 RPC/JPEG latest-frame extraction
void CoreAndInspectorTests::testHarmonyStackHilogAndHdcParsers() {
        const QStringList targets = HdcManager::parseListTargetsOutput(
            QStringLiteral("[Empty]\n123456789ABCDEF\n[Fail] foo\n"));
        QCOMPARE(targets, QStringList{QStringLiteral("123456789ABCDEF")});

        QSize dispSz;
        int dispDpi = 0;
        HdcManager::parseDisplayInfo(QStringLiteral("PhysicalSize: 1260x2720\ndensityRatio: 3.25\n"), dispSz, dispDpi);
        QCOMPARE(dispSz, QSize(1260, 2720));
        QCOMPARE(dispDpi, 520);

        const LogEntry hl = HilogStreamer::parseHilogLine(
            QStringLiteral("2026-12-04 03:15:01.234 1024 2048 W ArkUI : layout warning"));
        QCOMPARE(hl.level, QLatin1Char('W'));
        QCOMPARE(hl.tag, QStringLiteral("ArkUI"));

        const QString stackRaw = QStringLiteral(
            "===DL_HM_SECTION_ABILITIES===\n"
            "  Mission ID #7\n"
            "    AbilityRecord ID #1\n"
            "      bundle name [com.ohos.demo]\n"
            "      main name [EntryAbility]\n"
            "      state #FOREGROUND\n"
            "===DL_HM_SECTION_WINDOWS===\n"
            "Focus window: 15\n"
            "com.ohos.demo0 0 15 1 1 0 100 0 [ 0 0 1260 2720 ]\n"
            "ToastWin 0 16 2107 1 0 200 0 [ 100 200 300 80 ]\n");
        const PageStackSnapshot snap = HarmonyStackParser::parseCombinedDump(stackRaw);
        QCOMPARE(snap.tasks.size(), 1);
        QCOMPARE(snap.windows.size(), 2);
        QVERIFY(snap.windows[0].isPopupOrDialog); // ZOrd 200 sorted first (ToastWin)
        QVERIFY(snap.windows[1].isFocused);

        // 8012 RPC binary frame layout
        const QByteArray rpc = HdcMirrorSession::encodeRpcMessage(
            42, HdcMirrorSession::buildGestureRequest(QStringLiteral("pressBack")));
        QVERIFY(rpc.startsWith(HdcMirrorSession::kRpcHeader));
        QVERIFY(rpc.endsWith(HdcMirrorSession::kRpcTail));

        // extractLatestJpegFrame drops older frame and keeps latest
        QByteArray jpegStream;
        jpegStream.append("junk");
        jpegStream.append(QByteArray("\xFF\xD8old\xFF\xD9", 7));
        jpegStream.append(QByteArray("\xFF\xD8new_frame\xFF\xD9", 13));
        jpegStream.append(QByteArray("\xFF\xD8partial", 9));
        QByteArray latest;
        QVERIFY(HdcMirrorSession::extractLatestJpegFrame(jpegStream, latest));
        QCOMPARE(latest, QByteArray("\xFF\xD8new_frame\xFF\xD9", 13));
        QCOMPARE(jpegStream, QByteArray("\xFF\xD8partial", 9));
    }

    // 22. HarmonyOS stopCaptureScreen drain ignores fake JSON inside JPEG, split 0xFF, late start ACK, and >8MB fuse
void CoreAndInspectorTests::testHarmonyCaptureStopReplyWithPendingFrames() {
        HdcMirrorSession::StopDrainState st;
        // JPEG containing fake {"result":true}\n inside binary payload, plus split 0xFF/0xD8 across chunks
        QByteArray chunk1;
        chunk1.append('\xFF');
        QVERIFY(!HdcMirrorSession::consumeStopCaptureChunk(st, chunk1, 20, 10));

        QByteArray chunk2;
        chunk2.append('\xD8');
        chunk2.append("{\"result\":true}\n"); // Fake JSON inside JPEG MUST be ignored!
        chunk2.append("\xFF\xD9", 2);
        // Late startCaptureScreen ACK (session_id=10) MUST be ignored!
        chunk2.append("{\"session_id\":10,\"method\":\"Captures/startCaptureScreen\",\"result\":true}\n");
        QVERIFY(!HdcMirrorSession::consumeStopCaptureChunk(st, chunk2, 20, 10));
        QVERIFY(!st.gotStopTrue);

        // Real stop reply (session_id=20)
        QVERIFY(HdcMirrorSession::consumeStopCaptureChunk(
            st, QByteArray("{\"session_id\":20,\"result\":true}\n"), 20, 10));
        QVERIFY(st.gotStopTrue);

        // Fuse trips when exceeding maxDrainBytes
        HdcMirrorSession::StopDrainState fuseSt;
        QByteArray huge(2048, 'A');
        QVERIFY(!HdcMirrorSession::consumeStopCaptureChunk(fuseSt, huge, 20, 10, 1024));
        QVERIFY(fuseSt.fusedOverflow);
    }

    // 23. iOS devicectl, simctl, usbmuxd 16B plist & UDID normalization parsers
void CoreAndInspectorTests::testIosDevicectlSimctlAndUsbmuxParsers() {
        QCOMPARE(UsbmuxClient::normalizeUdid(QStringLiteral("00008130-0012ABCD")),
                 QStringLiteral("000081300012ABCD"));

        const QByteArray plistXml = R"(<?xml version="1.0" encoding="UTF-8"?>
<!DOCTYPE plist PUBLIC "-//Apple//DTD PLIST 1.0//EN" "http://www.apple.com/DTDs/PropertyList-1.0.dtd">
<plist version="1.0"><dict><key>DeviceList</key><array>
<dict><key>DeviceID</key><integer>7</integer><key>Properties</key><dict>
<key>ConnectionType</key><string>USB</string>
<key>SerialNumber</key><string>00008130-0012ABCD</string>
<key>ProductID</key><integer>4776</integer>
</dict></dict></array></dict></plist>)";

        const QByteArray pkt = UsbmuxClient::buildPacket(5, plistXml);
        uint32_t len = 0, ver = 0, msg = 0, tag = 0;
        QVERIFY(UsbmuxClient::parsePacketHeader(pkt.left(16), len, ver, msg, tag));
        QCOMPARE(len, static_cast<uint32_t>(16 + plistXml.size()));
        QCOMPARE(ver, UsbmuxClient::kProtocolVersionPlist);
        QCOMPARE(msg, UsbmuxClient::kMessagePlist);
        QCOMPARE(tag, 5U);

        const auto usbDevs = UsbmuxClient::parseListDevicesPlist(plistXml, true);
        QCOMPARE(usbDevs.size(), 1);
        QCOMPARE(usbDevs[0].deviceId, 7);

        const QByteArray devJson = R"({
            "result": { "devices": [
                {
                    "identifier": "id-1",
                    "connectionProperties": { "transportType": "wired", "tunnelState": "connected", "pairingState": "paired" },
                    "deviceProperties": { "name": "iPhone 16 Pro", "osVersionNumber": "18.2" },
                    "hardwareProperties": { "udid": "00008130-0012ABCD", "productType": "iPhone17,1" }
                },
                {
                    "identifier": "id-wifi-off",
                    "connectionProperties": { "transportType": "localNetwork", "tunnelState": "disconnected" },
                    "deviceProperties": { "name": "Offline WiFi Phone" },
                    "hardwareProperties": { "udid": "OFFLINE-WIFI" }
                }
            ]}
        })";
        const auto devList = IosDeviceManager::parseDevicectlJson(devJson);
        QCOMPARE(devList.size(), 1);
        QCOMPARE(devList[0].screenSize, QSize(1206, 2622));

        const QByteArray simJson = R"({
            "devices": {
                "com.apple.CoreSimulator.SimRuntime.iOS-18-2": [
                    { "udid": "SIM-UUID-1", "name": "iPhone 16 Pro", "state": "Booted" },
                    { "udid": "SIM-UUID-2", "name": "iPhone 15", "state": "Shutdown" }
                ]
            }
        })";
        const auto simList = IosDeviceManager::parseSimctlBootedJson(simJson);
        QCOMPARE(simList.size(), 1);
        QVERIFY(simList[0].isSimulator);

        const auto merged = IosDeviceManager::mergeDeviceSources(devList, simList, usbDevs);
        QCOMPARE(merged.size(), 2); // Deduplicated physical USB device + 1 booted simulator
    }

    // 24. Lookin Peertalk 16B, NSKeyedArchiver round-trip (with UIScrollView offset), Syslog, IndigoHID layout, Port conflict
void CoreAndInspectorTests::testIosLookinProtocolRoundTripAndSyslogParser() {
        // Peertalk 16B frame round-trip
        const QByteArray ptFrame = LookinProtocol::encodePeertalkFrame(LookinProtocol::kTypeHierarchy, 7, QByteArray("abc"));
        uint32_t ver = 0, type = 0, tag = 0, sz = 0;
        QVERIFY(LookinProtocol::parsePeertalkHeader(ptFrame.left(16), ver, type, tag, sz));
        QCOMPARE(ver, 1U);
        QCOMPARE(type, LookinProtocol::kTypeHierarchy);
        QCOMPARE(tag, 7U);
        QCOMPARE(sz, 3U);

        // Full NSKeyedArchiver round-trip including UIScrollView bounds.origin contentOffset subtraction
        const QByteArray archive = LookinProtocol::buildSyntheticTestHierarchyArchive();
        QVERIFY(!archive.isEmpty());
        ViewTreeArena arena;
        PageStackSnapshot stack;
        QString bundleId, err;
        QSize pxSize;
        int dpi = 0;
        QVERIFY2(LookinProtocol::parseArchivedHierarchyInfo(archive, arena, &stack, &bundleId, &pxSize, &dpi, &err),
                 qPrintable(err));
        QCOMPARE(bundleId, QStringLiteral("com.demo.lookin"));
        QCOMPARE(dpi, 480);
        QCOMPARE(pxSize, QSize(1170, 2532));
        QCOMPARE(arena.nodeCount(), size_t(3));

        // Label inside ScrollView (frame.y=50, bounds.origin.y=100) at frame (20,150) -> pt (20,100) -> px (60,300)
        const UiNode* lbl = arena.node(2);
        QVERIFY(lbl != nullptr);
        QCOMPARE(lbl->text, QStringLiteral("Hello Lookin"));
        QCOMPARE(lbl->ivarName, QStringLiteral("_titleLabel"));
        QCOMPARE(lbl->bounds.topLeft(), QPoint(60, 300));
        QCOMPARE(stack.tasks.size(), 1);
        QCOMPARE(stack.windows.size(), 1);

        // Dual-format iOS Syslog parser
        const LogEntry s1 = IosSyslogStreamer::parseSyslogLine(
            QStringLiteral("2026-12-04 03:10:12.123456+0800  localhost MyApp[1234]: <Error> something failed"));
        QCOMPARE(s1.tag, QStringLiteral("MyApp"));
        QCOMPARE(s1.pid, QStringLiteral("1234"));
        QCOMPARE(s1.level, QLatin1Char('E'));

        const LogEntry s2 = IosSyslogStreamer::parseSyslogLine(
            QStringLiteral("Dec  4 03:10:12 iPhone DemoApp[567] <Warning>: Low memory"));
        QCOMPARE(s2.tag, QStringLiteral("DemoApp"));
        QCOMPARE(s2.level, QLatin1Char('W'));

        // IndigoHID wire layout validation
        QVERIFY(IosSimulatorBridge::validateIndigoWireLayout());

        // Lookin single-connection port conflict diagnostic message
        LookinPortConflict conflict{true, 4321, 47164, QStringLiteral("Lookin")};
        const QString diag = LookinProtocol::formatPortConflictMessage(conflict);
        QVERIFY(diag.contains(QStringLiteral("Lookin")));
        QVERIFY(diag.contains(QStringLiteral("4321")));
        QVERIFY(diag.contains(QStringLiteral("47164")));
    }

QTEST_MAIN(CoreAndInspectorTests)
#include "test_core_and_inspector.moc"
