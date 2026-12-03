#include "ios/IosSimulatorBridge.h"

#import <Foundation/Foundation.h>
#import <IOSurface/IOSurface.h>
#import <objc/message.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <dlfcn.h>
#include <mach/mach_time.h>

namespace dl {

namespace {

struct IndigoPoint {
    double x;
    double y;
};

using MouseEventFn = void* (*)(IndigoPoint*, IndigoPoint*, uint32_t, uint32_t, IndigoPoint, uint32_t);
using ButtonEventFn = void* (*)(uint32_t, uint32_t, uint32_t);
using KeyboardEventFn = void* (*)(uint32_t, uint32_t);

struct SimulatorSymbols {
    bool loaded = false;
    MouseEventFn mouseFn = nullptr;
    ButtonEventFn buttonFn = nullptr;
    KeyboardEventFn keyboardFn = nullptr;
    QString error;
};

SimulatorSymbols& loadSimulatorFrameworks() {
    static SimulatorSymbols sym;
    static std::once_flag once;
    std::call_once(once, []() {
        const char* coreSimCandidates[] = {
            "/Library/Developer/PrivateFrameworks/CoreSimulator.framework/CoreSimulator",
            "/Applications/Xcode.app/Contents/Developer/Library/PrivateFrameworks/CoreSimulator.framework/CoreSimulator",
        };
        const char* simKitCandidates[] = {
            "/Applications/Xcode.app/Contents/Developer/Library/PrivateFrameworks/SimulatorKit.framework/SimulatorKit",
            "/Library/Developer/PrivateFrameworks/SimulatorKit.framework/SimulatorKit",
        };

        void* coreHandle = nullptr;
        for (const char* p : coreSimCandidates) {
            coreHandle = dlopen(p, RTLD_NOW | RTLD_GLOBAL);
            if (coreHandle) break;
        }
        void* kitHandle = nullptr;
        for (const char* p : simKitCandidates) {
            kitHandle = dlopen(p, RTLD_NOW | RTLD_GLOBAL);
            if (kitHandle) break;
        }

        if (!coreHandle || !kitHandle) {
            sym.error = QStringLiteral("无法动态加载 CoreSimulator / SimulatorKit（需要安装 Xcode）");
            return;
        }

        sym.mouseFn = reinterpret_cast<MouseEventFn>(dlsym(kitHandle, "IndigoHIDMessageForMouseNSEvent"));
        sym.buttonFn = reinterpret_cast<ButtonEventFn>(dlsym(kitHandle, "IndigoHIDMessageForButton"));
        sym.keyboardFn = reinterpret_cast<KeyboardEventFn>(dlsym(kitHandle, "IndigoHIDMessageForKeyboardArbitrary"));
        sym.loaded = (NSClassFromString(@"SimServiceContext") != nil);
        if (!sym.loaded) {
            sym.error = QStringLiteral("CoreSimulator 类未就绪");
        }
    });
    return sym;
}

} // namespace

struct IosSimulatorBridge::Impl {
    std::atomic_bool running{false};
    std::atomic_bool hidReady{false};
    FrameCallback onFrame;

    id simDevice = nil;
    id displayPort = nil;
    id hidClient = nil;
    NSUUID* callbackUuid = nil;
    IOSurfaceRef latestSurface = nullptr;
    uint32_t lastSeed = 0;
    uint64_t lastFrameNs = 0;

    dispatch_queue_t frameQueue = nullptr;
    dispatch_source_t fallbackTimer = nullptr;

    void deliverSurface(IOSurfaceRef surface) {
        if (!running.load() || !surface || !onFrame) return;

        const uint64_t nowNs = clock_gettime_nsec_np(CLOCK_UPTIME_RAW);
        const uint32_t seed = IOSurfaceGetSeed(surface);
        if (lastFrameNs != 0 && seed == lastSeed) {
            return;
        }
        if (lastFrameNs != 0 && (nowNs - lastFrameNs) < 15500000ULL) {
            return;
        }

        if (IOSurfaceLock(surface, kIOSurfaceLockReadOnly, nullptr) != kIOReturnSuccess) {
            return;
        }
        const void* base = IOSurfaceGetBaseAddress(surface);
        const int w = static_cast<int>(IOSurfaceGetWidth(surface));
        const int h = static_cast<int>(IOSurfaceGetHeight(surface));
        const int bpr = static_cast<int>(IOSurfaceGetBytesPerRow(surface));
        if (base && w > 0 && h > 0 && bpr >= w * 4) {
            lastSeed = seed;
            lastFrameNs = nowNs;
            onFrame(reinterpret_cast<const uint8_t*>(base), w, h, bpr);
        }
        IOSurfaceUnlock(surface, kIOSurfaceLockReadOnly, nullptr);
    }

    bool sendHidMessage(void* msg) {
        if (!hidClient || !msg) return false;
        @autoreleasepool {
            SEL sel = NSSelectorFromString(@"sendWithMessage:freeWhenDone:");
            if ([hidClient respondsToSelector:sel]) {
                ((void (*)(id, SEL, void*, BOOL))objc_msgSend)(hidClient, sel, msg, YES);
                return true;
            }
        }
        std::free(msg);
        return false;
    }
};

IosSimulatorBridge::IosSimulatorBridge() : m_impl(new Impl()) {}

IosSimulatorBridge::~IosSimulatorBridge() {
    stop();
    delete m_impl;
    m_impl = nullptr;
}

bool IosSimulatorBridge::validateIndigoWireLayout() {
    return sizeof(mach_msg_header_t) == 0x18 &&
           sizeof(DLIndigoTouch) == 0x70 &&
           sizeof(DLIndigoPayload) == 0x90 &&
           sizeof(DLIndigoMessage) == 0xB0 &&
           offsetof(DLIndigoMessage, innerSize) == 0x18 &&
           offsetof(DLIndigoMessage, payload) == 0x20 &&
           (sizeof(DLIndigoMessage) + sizeof(DLIndigoPayload) == 0x140);
}

bool IosSimulatorBridge::start(const QString& udid, FrameCallback onFrame, QString* errorOut) {
    stop();
    if (udid.isEmpty()) {
        if (errorOut) *errorOut = QStringLiteral("模拟器 UDID 为空");
        return false;
    }

    SimulatorSymbols& sym = loadSimulatorFrameworks();
    if (!sym.loaded) {
        if (errorOut) *errorOut = sym.error;
        return false;
    }

    @autoreleasepool {
        Class ctxClass = NSClassFromString(@"SimServiceContext");
        NSError* err = nil;
        SEL sharedSel = NSSelectorFromString(@"sharedServiceContextForDeveloperDir:error:");
        if (![ctxClass respondsToSelector:sharedSel]) {
            if (errorOut) *errorOut = QStringLiteral("CoreSimulator API 不兼容");
            return false;
        }
        id ctx = ((id (*)(id, SEL, id, NSError**))objc_msgSend)(ctxClass, sharedSel, nil, &err);
        if (!ctx) {
            if (errorOut) *errorOut = QStringLiteral("无法获取 SimServiceContext");
            return false;
        }

        SEL defSetSel = NSSelectorFromString(@"defaultDeviceSetWithError:");
        id devSet = ((id (*)(id, SEL, NSError**))objc_msgSend)(ctx, defSetSel, &err);
        NSDictionary* devsByUdid = [devSet valueForKey:@"devicesByUDID"];
        NSUUID* targetUuid = [[NSUUID alloc] initWithUUIDString:udid.toNSString()];
        id device = targetUuid ? [devsByUdid objectForKey:targetUuid] : nil;
        if (!device) {
            if (errorOut) *errorOut = QStringLiteral("未在 CoreSimulator 中找到目标模拟器: ") + udid;
            return false;
        }

        // Find primary screen port (displayClass == 0)
        id io = [device valueForKey:@"io"];
        NSArray* ioPorts = [io valueForKey:@"ioPorts"];
        id screenPort = nil;
        for (id port in ioPorts) {
            id descriptor = [port valueForKey:@"descriptor"];
            if (!descriptor) continue;
            NSString* clsName = NSStringFromClass([descriptor class]);
            if (![clsName containsString:@"Display"]) continue;
            NSNumber* dispClass = [descriptor valueForKey:@"displayClass"];
            if (!dispClass || dispClass.intValue == 0) {
                screenPort = port;
                break;
            }
        }
        if (!screenPort) {
            if (errorOut) *errorOut = QStringLiteral("未找到模拟器主屏幕 Display IO Port");
            return false;
        }

        // Bind Legacy HID client if available
        Class hidClass = NSClassFromString(@"SimDeviceLegacyHIDClient");
        if (hidClass) {
            SEL initHidSel = NSSelectorFromString(@"initWithDevice:error:");
            if ([hidClass instancesRespondToSelector:initHidSel]) {
                id client = ((id (*)(id, SEL, id, NSError**))objc_msgSend)([hidClass alloc], initHidSel, device, &err);
                if (client) {
                    m_impl->hidClient = client;
                    m_impl->hidReady.store(sym.mouseFn != nullptr);
                }
            }
        }

        m_impl->simDevice = device;
        m_impl->displayPort = screenPort;
        m_impl->onFrame = std::move(onFrame);
        m_impl->lastSeed = 0;
        m_impl->lastFrameNs = 0;
        m_impl->running.store(true);

        dispatch_queue_attr_t attr = dispatch_queue_attr_make_with_qos_class(
            DISPATCH_QUEUE_SERIAL, QOS_CLASS_USER_INTERACTIVE, 0);
        m_impl->frameQueue = dispatch_queue_create("com.droidlens.sim.frame", attr);

        id descriptor = [screenPort valueForKey:@"descriptor"];
        id stateObj = [descriptor valueForKey:@"state"];
        if (stateObj) {
            id surfObj = [stateObj valueForKey:@"ioSurface"];
            if (surfObj) {
                m_impl->latestSurface = (__bridge IOSurfaceRef)surfObj;
                CFRetain(m_impl->latestSurface);
            }
        }

        // Prefer Xcode 15+/26 registerScreenCallbacksWithUUID:callbackQueue:frameCallback:...
        Impl* implPtr = m_impl;
        SEL regModern = NSSelectorFromString(@"registerScreenCallbacksWithUUID:callbackQueue:frameCallback:");
        if ([descriptor respondsToSelector:regModern]) {
            m_impl->callbackUuid = [NSUUID UUID];
            void (^frameBlock)(id) = ^(id frame) {
                if (!implPtr->running.load()) return;
                id surf = [frame valueForKey:@"ioSurface"];
                if (surf) {
                    implPtr->deliverSurface((__bridge IOSurfaceRef)surf);
                }
            };
            ((void (*)(id, SEL, id, dispatch_queue_t, id))objc_msgSend)(
                descriptor, regModern, m_impl->callbackUuid, m_impl->frameQueue, frameBlock);
        }

        // 120ms GCD fallback refresh timer
        m_impl->fallbackTimer = dispatch_source_create(
            DISPATCH_SOURCE_TYPE_TIMER, 0, 0, m_impl->frameQueue);
        dispatch_source_set_timer(m_impl->fallbackTimer,
                                  dispatch_time(DISPATCH_TIME_NOW, 0),
                                  120 * NSEC_PER_MSEC, 15 * NSEC_PER_MSEC);
        dispatch_source_set_event_handler(m_impl->fallbackTimer, ^{
            if (!implPtr->running.load()) return;
            if (implPtr->latestSurface) {
                implPtr->deliverSurface(implPtr->latestSurface);
            }
        });
        dispatch_resume(m_impl->fallbackTimer);
    }

    return true;
}

void IosSimulatorBridge::stop() {
    if (!m_impl) return;
    m_impl->running.store(false);
    m_impl->hidReady.store(false);

    if (m_impl->fallbackTimer) {
        dispatch_source_cancel(m_impl->fallbackTimer);
        m_impl->fallbackTimer = nullptr;
    }
    if (m_impl->frameQueue) {
        dispatch_sync(m_impl->frameQueue, ^{});
        m_impl->frameQueue = nullptr;
    }
    if (m_impl->latestSurface) {
        CFRelease(m_impl->latestSurface);
        m_impl->latestSurface = nullptr;
    }
    m_impl->callbackUuid = nil;
    m_impl->displayPort = nil;
    m_impl->hidClient = nil;
    m_impl->simDevice = nil;
    m_impl->onFrame = nullptr;
}

bool IosSimulatorBridge::isRunning() const {
    return m_impl && m_impl->running.load();
}

bool IosSimulatorBridge::isHidReady() const {
    return m_impl && m_impl->hidReady.load();
}

bool IosSimulatorBridge::sendTouchRatio(double xRatio, double yRatio, bool down, uint32_t edge) {
    if (!isHidReady()) return false;
    SimulatorSymbols& sym = loadSimulatorFrameworks();
    if (!sym.mouseFn) return false;

    const double cx = std::clamp(xRatio, 0.0, 1.0);
    const double cy = std::clamp(yRatio, 0.0, 1.0);
    IndigoPoint pt{cx, cy};
    IndigoPoint scale{1.0, 1.0};

    void* tmplRaw = sym.mouseFn(&pt, nullptr, 0x32, down ? 1U : 2U, scale, edge);
    if (!tmplRaw) return false;

    auto* tmpl = reinterpret_cast<DLIndigoMessage*>(tmplRaw);
    tmpl->payload.touch.xRatio = cx;
    tmpl->payload.touch.yRatio = cy;

    // Allocate 320B (0x140) dual-payload IndigoHID message
    uint8_t* wire = static_cast<uint8_t*>(std::calloc(1, 0x140));
    if (!wire) {
        std::free(tmplRaw);
        return false;
    }

    auto* msg = reinterpret_cast<DLIndigoMessage*>(wire);
    std::memcpy(msg, tmpl, sizeof(DLIndigoMessage));
    msg->header.msgh_size = 0x140;
    msg->innerSize = 0x90;
    msg->eventType = 2;
    msg->payload.eventKind = 0x0B;
    msg->payload.timestamp = mach_absolute_time();

    auto* secondPayload = reinterpret_cast<DLIndigoPayload*>(wire + sizeof(DLIndigoMessage));
    std::memcpy(secondPayload, &msg->payload, sizeof(DLIndigoPayload));
    secondPayload->touch.field1 = 1;
    secondPayload->touch.field2 = 2;

    std::free(tmplRaw);
    return m_impl->sendHidMessage(wire);
}

bool IosSimulatorBridge::sendSwipeRatio(double x1, double y1, double x2, double y2,
                                        int steps, uint32_t edge) {
    if (!isHidReady()) return false;
    const int n = std::clamp(steps, 3, 24);
    if (!sendTouchRatio(x1, y1, true, edge)) return false;

    for (int i = 1; i <= n; ++i) {
        usleep(12 * 1000);
        const double t = static_cast<double>(i) / static_cast<double>(n);
        const double x = x1 + (x2 - x1) * t;
        const double y = y1 + (y2 - y1) * t;
        sendTouchRatio(x, y, true, edge);
    }
    usleep(10 * 1000);
    return sendTouchRatio(x2, y2, false, edge);
}

bool IosSimulatorBridge::sendLeftEdgeBack() {
    return sendSwipeRatio(0.015, 0.5, 0.65, 0.5, 10, 2);
}

bool IosSimulatorBridge::sendHardwareButton(uint32_t buttonCode) {
    if (!isHidReady()) return false;
    SimulatorSymbols& sym = loadSimulatorFrameworks();
    if (!sym.buttonFn) return false;

    void* downMsg = sym.buttonFn(buttonCode, 1, 0x33);
    if (!downMsg) return false;
    if (!m_impl->sendHidMessage(downMsg)) return false;
    usleep(45 * 1000);
    void* upMsg = sym.buttonFn(buttonCode, 2, 0x33);
    return upMsg ? m_impl->sendHidMessage(upMsg) : false;
}

bool IosSimulatorBridge::sendKeyUsage(uint32_t hidUsageCode) {
    if (!isHidReady()) return false;
    SimulatorSymbols& sym = loadSimulatorFrameworks();
    if (!sym.keyboardFn) return false;

    void* downMsg = sym.keyboardFn(hidUsageCode, 1);
    if (!downMsg) return false;
    if (!m_impl->sendHidMessage(downMsg)) return false;
    usleep(30 * 1000);
    void* upMsg = sym.keyboardFn(hidUsageCode, 2);
    return upMsg ? m_impl->sendHidMessage(upMsg) : false;
}

} // namespace dl
