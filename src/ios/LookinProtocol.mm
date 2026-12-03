#include "ios/LookinProtocol.h"

#include "ios/UsbmuxClient.h"

#import <Foundation/Foundation.h>

#include <QHash>
#include <QtEndian>

#include <algorithm>
#include <arpa/inet.h>
#include <cerrno>
#include <chrono>
#include <cmath>
#include <cstring>
#include <libproc.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <poll.h>
#include <sys/proc_info.h>
#include <sys/socket.h>
#include <unistd.h>
#include <vector>

// ============================================================================
// LookinServer NSSecureCoding Objective-C Model Classes
// ============================================================================

@interface DLLookinFallbackObj : NSObject <NSSecureCoding>
@end
@implementation DLLookinFallbackObj
+ (BOOL)supportsSecureCoding { return YES; }
- (instancetype)initWithCoder:(NSCoder*)coder { (void)coder; return [super init]; }
- (void)encodeWithCoder:(NSCoder*)coder { (void)coder; }
@end

@interface DLLookinUnarchiverDelegate : NSObject <NSKeyedUnarchiverDelegate>
@end
@implementation DLLookinUnarchiverDelegate
- (Class)unarchiver:(NSKeyedUnarchiver*)unarchiver cannotDecodeObjectOfClassName:(NSString*)name
    originalClasses:(NSArray<NSString*>*)classNames {
    (void)unarchiver; (void)name; (void)classNames;
    return [DLLookinFallbackObj class];
}
@end

@interface LookinIvarTrace : NSObject <NSSecureCoding>
@property (nonatomic, copy) NSString* hostClassName;
@property (nonatomic, copy) NSString* ivarName;
@end
@implementation LookinIvarTrace
+ (BOOL)supportsSecureCoding { return YES; }
- (instancetype)initWithCoder:(NSCoder*)c {
    if ((self = [super init])) {
        _hostClassName = [c decodeObjectForKey:@"hostClassName"];
        _ivarName = [c decodeObjectForKey:@"ivarName"];
    }
    return self;
}
- (void)encodeWithCoder:(NSCoder*)c {
    [c encodeObject:_hostClassName forKey:@"hostClassName"];
    [c encodeObject:_ivarName forKey:@"ivarName"];
}
@end

@interface LookinObject : NSObject <NSSecureCoding>
@property (nonatomic, assign) unsigned long oid;
@property (nonatomic, copy) NSString* rawClassName;
@property (nonatomic, copy) NSString* memoryAddress;
@property (nonatomic, copy) NSArray<LookinIvarTrace*>* ivarTraces;
@end
@implementation LookinObject
+ (BOOL)supportsSecureCoding { return YES; }
- (instancetype)initWithCoder:(NSCoder*)c {
    if ((self = [super init])) {
        _oid = static_cast<unsigned long>([c decodeInt64ForKey:@"oid"]);
        _rawClassName = [c decodeObjectForKey:@"rawClassName"];
        _memoryAddress = [c decodeObjectForKey:@"memoryAddress"];
        _ivarTraces = [c decodeObjectForKey:@"ivarTraces"];
    }
    return self;
}
- (void)encodeWithCoder:(NSCoder*)c {
    [c encodeInt64:static_cast<int64_t>(_oid) forKey:@"oid"];
    [c encodeObject:_rawClassName forKey:@"rawClassName"];
    [c encodeObject:_memoryAddress forKey:@"memoryAddress"];
    [c encodeObject:_ivarTraces forKey:@"ivarTraces"];
}
@end

@interface LookinAttribute : NSObject <NSSecureCoding>
@property (nonatomic, copy) NSString* identifier;
@property (nonatomic, strong) id value;
@property (nonatomic, assign) NSInteger attrType;
@end
@implementation LookinAttribute
+ (BOOL)supportsSecureCoding { return YES; }
- (instancetype)initWithCoder:(NSCoder*)c {
    if ((self = [super init])) {
        _identifier = [c decodeObjectForKey:@"identifier"];
        _value = [c decodeObjectForKey:@"value"];
        _attrType = [c decodeIntegerForKey:@"attrType"];
    }
    return self;
}
- (void)encodeWithCoder:(NSCoder*)c {
    [c encodeObject:_identifier forKey:@"identifier"];
    [c encodeObject:_value forKey:@"value"];
    [c encodeInteger:_attrType forKey:@"attrType"];
}
@end

@interface LookinAttributesSection : NSObject <NSSecureCoding>
@property (nonatomic, copy) NSString* identifier;
@property (nonatomic, copy) NSArray<LookinAttribute*>* attributes;
@end
@implementation LookinAttributesSection
+ (BOOL)supportsSecureCoding { return YES; }
- (instancetype)initWithCoder:(NSCoder*)c {
    if ((self = [super init])) {
        _identifier = [c decodeObjectForKey:@"identifier"];
        _attributes = [c decodeObjectForKey:@"attributes"];
    }
    return self;
}
- (void)encodeWithCoder:(NSCoder*)c {
    [c encodeObject:_identifier forKey:@"identifier"];
    [c encodeObject:_attributes forKey:@"attributes"];
}
@end

@interface LookinAttributesGroup : NSObject <NSSecureCoding>
@property (nonatomic, copy) NSString* identifier;
@property (nonatomic, copy) NSArray<LookinAttributesSection*>* attrSections;
@end
@implementation LookinAttributesGroup
+ (BOOL)supportsSecureCoding { return YES; }
- (instancetype)initWithCoder:(NSCoder*)c {
    if ((self = [super init])) {
        _identifier = [c decodeObjectForKey:@"identifier"];
        _attrSections = [c decodeObjectForKey:@"attrSections"];
    }
    return self;
}
- (void)encodeWithCoder:(NSCoder*)c {
    [c encodeObject:_identifier forKey:@"identifier"];
    [c encodeObject:_attrSections forKey:@"attrSections"];
}
@end

@interface LookinDisplayItemDetail : NSObject <NSSecureCoding>
@property (nonatomic, assign) unsigned long displayItemOid;
@property (nonatomic, copy) NSArray<LookinAttributesGroup*>* attributesGroupList;
@end
@implementation LookinDisplayItemDetail
+ (BOOL)supportsSecureCoding { return YES; }
- (instancetype)initWithCoder:(NSCoder*)c {
    if ((self = [super init])) {
        _displayItemOid = static_cast<unsigned long>([c decodeInt64ForKey:@"displayItemOid"]);
        _attributesGroupList = [c decodeObjectForKey:@"attributesGroupList"];
    }
    return self;
}
- (void)encodeWithCoder:(NSCoder*)c {
    [c encodeInt64:static_cast<int64_t>(_displayItemOid) forKey:@"displayItemOid"];
    [c encodeObject:_attributesGroupList forKey:@"attributesGroupList"];
}
@end

@interface LookinDisplayItem : NSObject <NSSecureCoding>
@property (nonatomic, assign) CGRect frame;
@property (nonatomic, assign) CGRect bounds;
@property (nonatomic, assign) BOOL isHidden;
@property (nonatomic, assign) float alpha;
@property (nonatomic, strong) LookinObject* viewObject;
@property (nonatomic, strong) LookinObject* layerObject;
@property (nonatomic, strong) LookinObject* hostViewControllerObject;
@property (nonatomic, copy) NSArray<LookinDisplayItem*>* subitems;
@property (nonatomic, copy) NSArray<LookinAttributesGroup*>* attributesGroupList;
@property (nonatomic, copy) NSString* title;
@end
@implementation LookinDisplayItem
+ (BOOL)supportsSecureCoding { return YES; }
- (instancetype)initWithCoder:(NSCoder*)c {
    if ((self = [super init])) {
        _frame = [c decodeRectForKey:@"frame"];
        _bounds = [c decodeRectForKey:@"bounds"];
        _isHidden = [c decodeBoolForKey:@"isHidden"];
        _alpha = [c containsValueForKey:@"alpha"] ? [c decodeFloatForKey:@"alpha"] : 1.0f;
        _viewObject = [c decodeObjectForKey:@"viewObject"];
        _layerObject = [c decodeObjectForKey:@"layerObject"];
        _hostViewControllerObject = [c decodeObjectForKey:@"hostViewControllerObject"];
        _subitems = [c decodeObjectForKey:@"subitems"];
        _attributesGroupList = [c decodeObjectForKey:@"attributesGroupList"];
        _title = [c decodeObjectForKey:@"title"];
    }
    return self;
}
- (void)encodeWithCoder:(NSCoder*)c {
    [c encodeRect:_frame forKey:@"frame"];
    [c encodeRect:_bounds forKey:@"bounds"];
    [c encodeBool:_isHidden forKey:@"isHidden"];
    [c encodeFloat:_alpha forKey:@"alpha"];
    [c encodeObject:_viewObject forKey:@"viewObject"];
    [c encodeObject:_layerObject forKey:@"layerObject"];
    [c encodeObject:_hostViewControllerObject forKey:@"hostViewControllerObject"];
    [c encodeObject:_subitems forKey:@"subitems"];
    [c encodeObject:_attributesGroupList forKey:@"attributesGroupList"];
    [c encodeObject:_title forKey:@"title"];
}
@end

@interface LookinAppInfo : NSObject <NSSecureCoding>
@property (nonatomic, copy) NSString* appName;
@property (nonatomic, copy) NSString* appBundleIdentifier;
@property (nonatomic, assign) double screenWidth;
@property (nonatomic, assign) double screenHeight;
@property (nonatomic, assign) double screenScale;
@end
@implementation LookinAppInfo
+ (BOOL)supportsSecureCoding { return YES; }
- (instancetype)initWithCoder:(NSCoder*)c {
    if ((self = [super init])) {
        _appName = [c decodeObjectForKey:@"appName"];
        _appBundleIdentifier = [c decodeObjectForKey:@"appBundleIdentifier"];
        _screenWidth = [c decodeDoubleForKey:@"screenWidth"];
        _screenHeight = [c decodeDoubleForKey:@"screenHeight"];
        _screenScale = [c containsValueForKey:@"screenScale"] ? [c decodeDoubleForKey:@"screenScale"] : 3.0;
    }
    return self;
}
- (void)encodeWithCoder:(NSCoder*)c {
    [c encodeObject:_appName forKey:@"appName"];
    [c encodeObject:_appBundleIdentifier forKey:@"appBundleIdentifier"];
    [c encodeDouble:_screenWidth forKey:@"screenWidth"];
    [c encodeDouble:_screenHeight forKey:@"screenHeight"];
    [c encodeDouble:_screenScale forKey:@"screenScale"];
}
@end

@interface LookinHierarchyInfo : NSObject <NSSecureCoding>
@property (nonatomic, strong) LookinAppInfo* appInfo;
@property (nonatomic, copy) NSArray<LookinDisplayItem*>* displayItems;
@end
@implementation LookinHierarchyInfo
+ (BOOL)supportsSecureCoding { return YES; }
- (instancetype)initWithCoder:(NSCoder*)c {
    if ((self = [super init])) {
        _appInfo = [c decodeObjectForKey:@"appInfo"];
        _displayItems = [c decodeObjectForKey:@"displayItems"];
    }
    return self;
}
- (void)encodeWithCoder:(NSCoder*)c {
    [c encodeObject:_appInfo forKey:@"appInfo"];
    [c encodeObject:_displayItems forKey:@"displayItems"];
}
@end

@interface LookinStaticAsyncUpdateTask : NSObject <NSSecureCoding>
@property (nonatomic, assign) unsigned long oid;
@property (nonatomic, assign) NSInteger taskType;
@property (nonatomic, assign) NSInteger attrRequest;
@end
@implementation LookinStaticAsyncUpdateTask
+ (BOOL)supportsSecureCoding { return YES; }
- (instancetype)initWithCoder:(NSCoder*)c {
    if ((self = [super init])) {
        _oid = static_cast<unsigned long>([c decodeInt64ForKey:@"oid"]);
        _taskType = [c decodeIntegerForKey:@"taskType"];
        _attrRequest = [c decodeIntegerForKey:@"attrRequest"];
    }
    return self;
}
- (void)encodeWithCoder:(NSCoder*)c {
    [c encodeInt64:static_cast<int64_t>(_oid) forKey:@"oid"];
    [c encodeInteger:_taskType forKey:@"taskType"];
    [c encodeInteger:_attrRequest forKey:@"attrRequest"];
}
@end

@interface LookinAttributeModification : NSObject <NSSecureCoding>
@property (nonatomic, assign) unsigned long targetOid;
@property (nonatomic, copy) NSString* setterString;
@property (nonatomic, strong) id value;
@property (nonatomic, assign) NSInteger attrType;
@end
@implementation LookinAttributeModification
+ (BOOL)supportsSecureCoding { return YES; }
- (instancetype)initWithCoder:(NSCoder*)c {
    if ((self = [super init])) {
        _targetOid = static_cast<unsigned long>([c decodeInt64ForKey:@"targetOid"]);
        _setterString = [c decodeObjectForKey:@"setterString"];
        _value = [c decodeObjectForKey:@"value"];
        _attrType = [c decodeIntegerForKey:@"attrType"];
    }
    return self;
}
- (void)encodeWithCoder:(NSCoder*)c {
    [c encodeInt64:static_cast<int64_t>(_targetOid) forKey:@"targetOid"];
    [c encodeObject:_setterString forKey:@"setterString"];
    [c encodeObject:_value forKey:@"value"];
    [c encodeInteger:_attrType forKey:@"attrType"];
}
@end

// ============================================================================
// C++ / Objective-C++ Implementation
// ============================================================================

namespace dl {

namespace {

int connectLocalhostPort(uint16_t port, int timeoutMs) {
    const int fd = ::socket(AF_INET, SOCK_STREAM, 0);
    if (fd < 0) return -1;
    int one = 1;
    ::setsockopt(fd, IPPROTO_TCP, TCP_NODELAY, &one, sizeof(one));
#ifdef SO_NOSIGPIPE
    ::setsockopt(fd, SOL_SOCKET, SO_NOSIGPIPE, &one, sizeof(one));
#endif
    struct timeval tv {};
    tv.tv_sec = timeoutMs / 1000;
    tv.tv_usec = (timeoutMs % 1000) * 1000;
    ::setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
    ::setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof(tv));

    struct sockaddr_in addr {};
    addr.sin_family = AF_INET;
    addr.sin_port = htons(port);
    ::inet_pton(AF_INET, "127.0.0.1", &addr.sin_addr);
    if (::connect(fd, reinterpret_cast<struct sockaddr*>(&addr), sizeof(addr)) != 0) {
        ::close(fd);
        return -1;
    }
    return fd;
}

bool sendAllFd(int fd, const QByteArray& data, int timeoutMs) {
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(timeoutMs);
    qsizetype sent = 0;
    while (sent < data.size()) {
        const auto now = std::chrono::steady_clock::now();
        if (now >= deadline) return false;
        const int rem = static_cast<int>(
            std::chrono::duration_cast<std::chrono::milliseconds>(deadline - now).count());
        struct pollfd pfd { fd, POLLOUT, 0 };
        if (::poll(&pfd, 1, std::max(1, rem)) <= 0) return false;
        const ssize_t n = ::send(fd, data.constData() + sent,
                                 static_cast<size_t>(data.size() - sent), 0);
        if (n > 0) sent += static_cast<qsizetype>(n);
        else if (n < 0 && errno == EINTR) continue;
        else return false;
    }
    return true;
}

bool recvExactFd(int fd, char* dst, size_t len, int timeoutMs) {
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(timeoutMs);
    size_t got = 0;
    while (got < len) {
        const auto now = std::chrono::steady_clock::now();
        if (now >= deadline) return false;
        const int rem = static_cast<int>(
            std::chrono::duration_cast<std::chrono::milliseconds>(deadline - now).count());
        struct pollfd pfd { fd, POLLIN, 0 };
        if (::poll(&pfd, 1, std::max(1, rem)) <= 0) return false;
        const ssize_t n = ::recv(fd, dst + got, len - got, 0);
        if (n > 0) got += static_cast<size_t>(n);
        else if (n < 0 && errno == EINTR) continue;
        else return false;
    }
    return true;
}

bool peertalkRequest(int fd, uint32_t type, uint32_t tag, const QByteArray& reqPayload,
                     int timeoutMs, QByteArray& respPayload) {
    if (!sendAllFd(fd, LookinProtocol::encodePeertalkFrame(type, tag, reqPayload), timeoutMs)) {
        return false;
    }
    QByteArray hdr(16, Qt::Uninitialized);
    if (!recvExactFd(fd, hdr.data(), 16, timeoutMs)) {
        return false;
    }
    uint32_t ver = 0, rType = 0, rTag = 0, rSize = 0;
    if (!LookinProtocol::parsePeertalkHeader(hdr, ver, rType, rTag, rSize) ||
        rSize > LookinProtocol::kMaxPeertalkPayload) {
        return false;
    }
    respPayload.resize(static_cast<qsizetype>(rSize));
    if (rSize > 0 && !recvExactFd(fd, respPayload.data(), rSize, timeoutMs)) {
        return false;
    }
    return true;
}

QString formatRgbaArrayToHex(NSArray* arr) {
    if (![arr isKindOfClass:[NSArray class]] || arr.count < 3) return {};
    const double r = std::clamp([[arr objectAtIndex:0] doubleValue], 0.0, 1.0);
    const double g = std::clamp([[arr objectAtIndex:1] doubleValue], 0.0, 1.0);
    const double b = std::clamp([[arr objectAtIndex:2] doubleValue], 0.0, 1.0);
    const double a = arr.count >= 4 ? std::clamp([[arr objectAtIndex:3] doubleValue], 0.0, 1.0) : 1.0;
    return QString::asprintf("#%02X%02X%02X%02X",
                             static_cast<int>(std::lround(a * 255.0)),
                             static_cast<int>(std::lround(r * 255.0)),
                             static_cast<int>(std::lround(g * 255.0)),
                             static_cast<int>(std::lround(b * 255.0)));
}

void applyAttributesGroupList(NSArray<LookinAttributesGroup*>* groups, UiNode& node) {
    if (![groups isKindOfClass:[NSArray class]]) return;
    for (LookinAttributesGroup* grp in groups) {
        if (![grp isKindOfClass:[LookinAttributesGroup class]]) continue;
        for (LookinAttributesSection* sec in grp.attrSections) {
            if (![sec isKindOfClass:[LookinAttributesSection class]]) continue;
            for (LookinAttribute* attr in sec.attributes) {
                if (![attr isKindOfClass:[LookinAttribute class]] || !attr.identifier) continue;
                const QString id = QString::fromNSString(attr.identifier);
                if (id == QStringLiteral("lb_t_t") || id == QStringLiteral("te_t_t") || id == QStringLiteral("tf_t_t")) {
                    if ([attr.value isKindOfClass:[NSString class]]) {
                        node.text = QString::fromNSString((NSString*)attr.value);
                        node.viewType = 1;
                    }
                } else if (id.endsWith(QStringLiteral("_t_c"))) {
                    const QString hex = formatRgbaArrayToHex(attr.value);
                    if (!hex.isEmpty()) node.textColor = hex;
                } else if (id == QStringLiteral("vl_bg_bg")) {
                    const QString hex = formatRgbaArrayToHex(attr.value);
                    if (!hex.isEmpty()) node.backgroundColor = hex;
                } else if (id.endsWith(QStringLiteral("_f_s"))) {
                    if ([attr.value isKindOfClass:[NSNumber class]]) {
                        node.textSizeSp = [(NSNumber*)attr.value floatValue];
                    }
                } else if (id == QStringLiteral("iv_n_n")) {
                    if ([attr.value isKindOfClass:[NSString class]]) {
                        node.drawableTag = QString::fromNSString((NSString*)attr.value);
                        node.viewType = 2;
                    }
                } else if (id == QStringLiteral("vl_im_i")) {
                    if ([attr.value isKindOfClass:[NSNumber class]] && [(NSNumber*)attr.value boolValue]) {
                        node.flags |= UiFlagClickable;
                    }
                } else if (id == QStringLiteral("ct_es_e")) {
                    if ([attr.value isKindOfClass:[NSNumber class]]) {
                        if ([(NSNumber*)attr.value boolValue]) node.flags |= UiFlagEnabled;
                        else node.flags &= ~UiFlagEnabled;
                    }
                } else if (id == QStringLiteral("ct_es_s")) {
                    if ([attr.value isKindOfClass:[NSNumber class]] && [(NSNumber*)attr.value boolValue]) {
                        node.flags |= UiFlagSelected;
                    }
                }
            }
        }
    }
}

void traverseLookinItem(LookinDisplayItem* item,
                        uint32_t parentId,
                        double parentOriginXPt,
                        double parentOriginYPt,
                        bool parentVisible,
                        double scale,
                        const QString& bundleId,
                        ViewTreeArena& arena,
                        PageStackSnapshot* stackOut,
                        QStringList& seenVcs) {
    if (![item isKindOfClass:[LookinDisplayItem class]]) return;

    UiNode node;
    node.packageName = bundleId;

    LookinObject* primaryObj = item.viewObject ? item.viewObject : item.layerObject;
    if (primaryObj) {
        if (primaryObj.rawClassName) {
            node.className = QString::fromNSString(primaryObj.rawClassName);
            node.shortClass = UiNode::computeShortClass(node.className);
        }
        if (primaryObj.memoryAddress) {
            node.memAddr = QString::fromNSString(primaryObj.memoryAddress);
        }
        if ([primaryObj.ivarTraces isKindOfClass:[NSArray class]] && primaryObj.ivarTraces.count > 0) {
            LookinIvarTrace* trace = primaryObj.ivarTraces.firstObject;
            if ([trace isKindOfClass:[LookinIvarTrace class]] && trace.ivarName) {
                node.ivarName = QString::fromNSString(trace.ivarName);
            }
        }
    }
    if (item.viewObject) node.lookinViewOid = item.viewObject.oid;
    if (item.layerObject) node.lookinLayerOid = item.layerObject.oid;
    if (item.hostViewControllerObject && item.hostViewControllerObject.rawClassName) {
        node.hostViewController = QString::fromNSString(item.hostViewControllerObject.rawClassName);
        if (arena.activityName().isEmpty()) {
            arena.setActivityName(node.hostViewController);
        }
        if (stackOut && !seenVcs.contains(node.hostViewController)) {
            seenVcs << node.hostViewController;
            if (stackOut->tasks.isEmpty()) {
                ActivityTaskInfo task;
                task.taskId = 0;
                task.affinity = bundleId;
                task.isVisible = true;
                task.isFocused = true;
                stackOut->tasks.push_back(task);
            }
            ActivityRecordInfo rec;
            rec.packageName = bundleId;
            rec.className = node.hostViewController;
            rec.shortName = UiNode::computeShortClass(node.hostViewController);
            rec.componentName = bundleId + QLatin1Char('/') + node.hostViewController;
            rec.state = QStringLiteral("ACTIVE");
            rec.isFocused = (seenVcs.size() == 1);
            rec.isTopResumed = rec.isFocused;
            if (rec.isFocused) {
                stackOut->focusedPackage = bundleId;
                stackOut->focusedActivity = node.hostViewController;
            }
            stackOut->tasks.first().activities.push_back(std::move(rec));
        }
    }

    if (item.title && item.title.length > 0 && node.text.isEmpty()) {
        node.text = QString::fromNSString(item.title);
    }

    const double absXPt = parentOriginXPt + item.frame.origin.x;
    const double absYPt = parentOriginYPt + item.frame.origin.y;
    const double wPt = item.frame.size.width;
    const double hPt = item.frame.size.height;

    const int pxL = static_cast<int>(std::lround(absXPt * scale));
    const int pxT = static_cast<int>(std::lround(absYPt * scale));
    const int pxR = static_cast<int>(std::lround((absXPt + wPt) * scale));
    const int pxB = static_cast<int>(std::lround((absYPt + hPt) * scale));
    if (pxR > pxL && pxB > pxT) {
        node.bounds = QRect(QPoint(pxL, pxT), QPoint(pxR - 1, pxB - 1));
    }

    node.alpha = std::clamp(item.alpha, 0.0f, 1.0f);
    const bool selfVisible = parentVisible && !item.isHidden && (node.alpha > 0.001f);
    node.visibilityChar = item.isHidden ? QLatin1Char('G') : QLatin1Char('V');
    node.flags = UiFlagEnabled;
    if (selfVisible && !node.bounds.isEmpty()) node.flags |= UiFlagVisible;

    applyAttributesGroupList(item.attributesGroupList, node);

    // Record UIWindow entries for PageStackSnapshot
    if (stackOut && node.className.contains(QStringLiteral("Window"), Qt::CaseInsensitive)) {
        WindowLayerInfo win;
        win.zOrder = stackOut->windows.size();
        win.name = node.className;
        win.packageName = bundleId;
        win.typeName = QStringLiteral("UIWindow");
        win.frame = node.bounds;
        win.isVisible = selfVisible;
        win.isFocused = (stackOut->windows.isEmpty());
        if (win.isFocused) stackOut->focusedWindow = win.name;
        stackOut->windows.push_back(std::move(win));
    }

    const uint32_t id = arena.addNode(parentId, std::move(node));

    // Subtract item.bounds.origin so UIScrollView.contentOffset aligns children accurately
    const double childOriginXPt = absXPt - item.bounds.origin.x;
    const double childOriginYPt = absYPt - item.bounds.origin.y;
    for (LookinDisplayItem* sub in item.subitems) {
        traverseLookinItem(sub, id, childOriginXPt, childOriginYPt, selfVisible,
                           scale, bundleId, arena, stackOut, seenVcs);
    }
}

id unarchiveLookinObject(const QByteArray& data, QString* errorOut = nullptr) {
    @autoreleasepool {
        NSData* nsData = [NSData dataWithBytes:data.constData() length:static_cast<NSUInteger>(data.size())];
        NSError* err = nil;
        NSKeyedUnarchiver* unarchiver = [[NSKeyedUnarchiver alloc] initForReadingFromData:nsData error:&err];
        if (!unarchiver) {
            if (errorOut) *errorOut = QStringLiteral("NSKeyedUnarchiver 初始化失败");
            return nil;
        }
        unarchiver.requiresSecureCoding = NO;
        DLLookinUnarchiverDelegate* delegate = [[DLLookinUnarchiverDelegate alloc] init];
        unarchiver.delegate = delegate;
        id root = [unarchiver decodeObjectForKey:NSKeyedArchiveRootObjectKey];
        [unarchiver finishDecoding];
        if (!root && errorOut) {
            *errorOut = QStringLiteral("NSKeyedUnarchiver 解档根对象为空");
        }
        return root;
    }
}

QByteArray archiveLookinObject(id obj) {
    @autoreleasepool {
        NSError* err = nil;
        NSData* data = [NSKeyedArchiver archivedDataWithRootObject:obj requiringSecureCoding:NO error:&err];
        if (!data) return {};
        return QByteArray(reinterpret_cast<const char*>(data.bytes), static_cast<qsizetype>(data.length));
    }
}

int openLookinSocket(const QString& udid, bool isSimulator, const QString& preferredEngine, QString* errorOut) {
    const bool useSim = (preferredEngine == QStringLiteral("lookin_sim")) ||
                        (preferredEngine != QStringLiteral("lookin_usb") && isSimulator);

    if (useSim) {
        for (uint16_t port = 47164; port <= 47169; ++port) {
            const int fd = connectLocalhostPort(port, 350);
            if (fd < 0) continue;
            QByteArray pingResp;
            if (peertalkRequest(fd, LookinProtocol::kTypePing, 1, {}, 400, pingResp)) {
                return fd;
            }
            ::close(fd);
        }
        const auto conflict = LookinProtocol::diagnoseLocalPortConflict(47164, 47169);
        if (conflict.found) {
            if (errorOut) *errorOut = LookinProtocol::formatPortConflictMessage(conflict);
        } else if (errorOut) {
            *errorOut = QStringLiteral("未在模拟器本地端口 47164..47169 发现运行中的 LookinServer（请确认 App 已集成 LookinServer 且位于前台）");
        }
        return -1;
    }

    QString usbErr;
    const int devId = UsbmuxClient::findDeviceIdByUdid(udid, &usbErr);
    if (devId < 0) {
        if (errorOut) *errorOut = usbErr;
        return -1;
    }

    for (uint16_t port = 47175; port <= 47179; ++port) {
        const int fd = UsbmuxClient::connectToDevicePort(devId, port, 700);
        if (fd < 0) continue;
        QByteArray pingResp;
        if (peertalkRequest(fd, LookinProtocol::kTypePing, 1, {}, 700, pingResp)) {
            return fd;
        }
        ::close(fd);
    }

    if (errorOut) {
        *errorOut = QStringLiteral("未在 USB 端口 47175..47179 发现响应的 LookinServer（请确认真机 App 集成 LookinServer 且处于前台）");
    }
    return -1;
}

} // namespace

QByteArray LookinProtocol::encodePeertalkFrame(uint32_t type, uint32_t tag, const QByteArray& payload) {
    uint32_t hdr[4] = {
        qToBigEndian(kPeertalkVersion),
        qToBigEndian(type),
        qToBigEndian(tag),
        qToBigEndian(static_cast<uint32_t>(payload.size())),
    };
    QByteArray out;
    out.reserve(16 + payload.size());
    out.append(reinterpret_cast<const char*>(hdr), 16);
    out.append(payload);
    return out;
}

bool LookinProtocol::parsePeertalkHeader(const QByteArray& raw16,
                                         uint32_t& version,
                                         uint32_t& type,
                                         uint32_t& tag,
                                         uint32_t& payloadSize) {
    if (raw16.size() < 16) return false;
    uint32_t hdr[4]{};
    std::memcpy(hdr, raw16.constData(), 16);
    version = qFromBigEndian(hdr[0]);
    type = qFromBigEndian(hdr[1]);
    tag = qFromBigEndian(hdr[2]);
    payloadSize = qFromBigEndian(hdr[3]);
    return version == kPeertalkVersion && payloadSize <= kMaxPeertalkPayload;
}

bool LookinProtocol::parseArchivedHierarchyInfo(const QByteArray& archiveData,
                                                ViewTreeArena& arena,
                                                PageStackSnapshot* pageStackOut,
                                                QString* bundleIdOut,
                                                QSize* screenPixelSizeOut,
                                                int* densityDpiOut,
                                                QString* errorOut) {
    arena.clear();
    arena.setSourceEngine(QStringLiteral("Lookin"));

    @autoreleasepool {
        id root = unarchiveLookinObject(archiveData, errorOut);
        if (![root isKindOfClass:[LookinHierarchyInfo class]]) {
            if (errorOut && errorOut->isEmpty()) {
                *errorOut = QStringLiteral("Lookin 解档根对象不是 LookinHierarchyInfo");
            }
            return false;
        }
        LookinHierarchyInfo* info = (LookinHierarchyInfo*)root;
        double scale = 3.0;
        QString bundleId;
        if ([info.appInfo isKindOfClass:[LookinAppInfo class]]) {
            if (info.appInfo.screenScale > 0.5) scale = info.appInfo.screenScale;
            if (info.appInfo.appBundleIdentifier) {
                bundleId = QString::fromNSString(info.appInfo.appBundleIdentifier);
            }
            if (info.appInfo.screenWidth > 0 && info.appInfo.screenHeight > 0) {
                const QSize pxSize(static_cast<int>(std::lround(info.appInfo.screenWidth * scale)),
                                   static_cast<int>(std::lround(info.appInfo.screenHeight * scale)));
                arena.setScreenSize(pxSize);
                if (screenPixelSizeOut) *screenPixelSizeOut = pxSize;
            }
        }
        arena.setPackageName(bundleId);
        if (bundleIdOut) *bundleIdOut = bundleId;
        if (densityDpiOut) *densityDpiOut = static_cast<int>(std::lround(scale * 160.0));

        if (pageStackOut) {
            *pageStackOut = PageStackSnapshot{};
            pageStackOut->sourcePlatform = QStringLiteral("iOS");
        }

        QStringList seenVcs;
        for (LookinDisplayItem* item in info.displayItems) {
            traverseLookinItem(item, kInvalidNode, 0.0, 0.0, true, scale,
                               bundleId, arena, pageStackOut, seenVcs);
        }
    }

    if (arena.isEmpty()) {
        if (errorOut) *errorOut = QStringLiteral("Lookin 层级树为空");
        return false;
    }
    return true;
}

LookinPortConflict LookinProtocol::diagnoseLocalPortConflict(uint16_t startPort, uint16_t endPort) {
    LookinPortConflict conflict;
    const int bytesNeeded = proc_listallpids(nullptr, 0);
    if (bytesNeeded <= 0) return conflict;

    std::vector<pid_t> pids(static_cast<size_t>(bytesNeeded / sizeof(pid_t)) + 64);
    const int count = proc_listallpids(pids.data(), static_cast<int>(pids.size() * sizeof(pid_t)));
    if (count <= 0) return conflict;

    const pid_t selfPid = ::getpid();
    for (int i = 0; i < count; ++i) {
        const pid_t pid = pids[static_cast<size_t>(i)];
        if (pid <= 0 || pid == selfPid) continue;

        const int fdBufSize = proc_pidinfo(pid, PROC_PIDLISTFDS, 0, nullptr, 0);
        if (fdBufSize <= 0) continue;

        std::vector<proc_fdinfo> fds(static_cast<size_t>(fdBufSize / sizeof(proc_fdinfo)) + 8);
        const int actualBytes = proc_pidinfo(pid, PROC_PIDLISTFDS, 0, fds.data(),
                                             static_cast<int>(fds.size() * sizeof(proc_fdinfo)));
        const int fdCount = actualBytes / static_cast<int>(sizeof(proc_fdinfo));

        for (int j = 0; j < fdCount; ++j) {
            if (fds[static_cast<size_t>(j)].proc_fdtype != PROX_FDTYPE_SOCKET) continue;
            struct socket_fdinfo sockInfo {};
            const int r = proc_pidfdinfo(pid, fds[static_cast<size_t>(j)].proc_fd,
                                         PROC_PIDFDSOCKETINFO, &sockInfo, sizeof(sockInfo));
            if (r != static_cast<int>(sizeof(sockInfo))) continue;
            if (sockInfo.psi.soi_family != AF_INET || sockInfo.psi.soi_kind != SOCKINFO_TCP) continue;

            const uint16_t localPort = ntohs(static_cast<uint16_t>(sockInfo.psi.soi_proto.pri_tcp.tcpsi_ini.insi_lport));
            const uint16_t remotePort = ntohs(static_cast<uint16_t>(sockInfo.psi.soi_proto.pri_tcp.tcpsi_ini.insi_fport));
            const int tcpState = sockInfo.psi.soi_proto.pri_tcp.tcpsi_state;

            // Detect established client holding 127.0.0.1:47164..47169 (or server listening on it)
            const bool matchedRemote = (remotePort >= startPort && remotePort <= endPort && tcpState == TSI_S_ESTABLISHED);
            const bool matchedLocal = (localPort >= startPort && localPort <= endPort && tcpState == TSI_S_ESTABLISHED);
            if (matchedRemote || matchedLocal) {
                char nameBuf[PROC_PIDPATHINFO_MAXSIZE]{};
                proc_name(pid, nameBuf, sizeof(nameBuf));
                const QString procName = QString::fromUtf8(nameBuf);
                // Ignore simulator app processes themselves when looking for competing Lookin client
                if (procName.contains(QStringLiteral("Lookin"), Qt::CaseInsensitive) || matchedRemote) {
                    conflict.found = true;
                    conflict.pid = pid;
                    conflict.port = matchedRemote ? remotePort : localPort;
                    conflict.processName = procName.isEmpty() ? QStringLiteral("PID %1").arg(pid) : procName;
                    return conflict;
                }
            }
        }
    }
    return conflict;
}

QString LookinProtocol::formatPortConflictMessage(const LookinPortConflict& conflict) {
    if (!conflict.found) {
        return QStringLiteral("未检测到 Lookin 本地端口占用冲突");
    }
    return QStringLiteral("检测到本机进程 %1 (PID %2) 正占用 Lookin 端口 127.0.0.1:%3，LookinServer 为单连接独占协议，请先关闭该客户端后重试")
        .arg(conflict.processName)
        .arg(conflict.pid)
        .arg(conflict.port);
}

LookinGrabResult LookinProtocol::grabHierarchy(const QString& udid, bool isSimulator,
                                               const QString& preferredEngine) {
    LookinGrabResult res;
    QString err;
    const int fd = openLookinSocket(udid, isSimulator, preferredEngine, &err);
    if (fd < 0) {
        res.error = err;
        return res;
    }

    QByteArray hierBytes;
    if (!peertalkRequest(fd, kTypeHierarchy, 2, {}, 5000, hierBytes)) {
        ::close(fd);
        res.error = QStringLiteral("从 LookinServer 拉取层级树失败或超时");
        return res;
    }

    res.arena = std::make_shared<ViewTreeArena>();
    if (!parseArchivedHierarchyInfo(hierBytes, *res.arena, &res.pageStack,
                                    &res.bundleId, &res.screenPixelSize, &res.densityDpi, &err)) {
        ::close(fd);
        res.error = err;
        return res;
    }

    // Selective no-screenshot detail enrichment for up to 140 visible text/image/button nodes (2600ms budget)
    @autoreleasepool {
        NSMutableArray<LookinStaticAsyncUpdateTask*>* tasks = [NSMutableArray array];
        QHash<uint64_t, uint32_t> nodeByOid;
        for (const UiNode& n : res.arena->nodes()) {
            if (!n.isVisible()) continue;
            const auto cat = n.category();
            if (cat != ViewCategory::Text && cat != ViewCategory::Image && cat != ViewCategory::Button) {
                continue;
            }
            const uint64_t oid = n.lookinViewOid != 0 ? n.lookinViewOid : n.lookinLayerOid;
            if (oid == 0 || nodeByOid.contains(oid)) continue;

            LookinStaticAsyncUpdateTask* t = [[LookinStaticAsyncUpdateTask alloc] init];
            t.oid = static_cast<unsigned long>(oid);
            t.taskType = 0;     // NoScreenshot
            t.attrRequest = 1;  // Need
            [tasks addObject:t];
            nodeByOid.insert(oid, n.id);
            if (static_cast<int>(tasks.count) >= kMaxDetailNodes) break;
        }

        if (tasks.count > 0) {
            const QByteArray reqPayload = archiveLookinObject(tasks);
            QByteArray detailResp;
            if (!reqPayload.isEmpty() &&
                peertalkRequest(fd, kTypeHierarchyDetails, 3, reqPayload, kDetailBudgetMs, detailResp)) {
                id decoded = unarchiveLookinObject(detailResp);
                if ([decoded isKindOfClass:[NSArray class]]) {
                    for (LookinDisplayItemDetail* detail in (NSArray*)decoded) {
                        if (![detail isKindOfClass:[LookinDisplayItemDetail class]]) continue;
                        const auto it = nodeByOid.constFind(detail.displayItemOid);
                        if (it != nodeByOid.constEnd()) {
                            if (UiNode* node = res.arena->node(it.value())) {
                                applyAttributesGroupList(detail.attributesGroupList, *node);
                            }
                        }
                    }
                }
            }
        }
    }

    ::close(fd);
    res.ok = true;
    return res;
}

bool LookinProtocol::applyRuntimeEdits(const QString& udid, bool isSimulator,
                                       const QString& preferredEngine,
                                       const QVector<LookinAttrEdit>& edits,
                                       QString* errorOut) {
    if (edits.isEmpty()) {
        if (errorOut) *errorOut = QStringLiteral("没有待提交的 Lookin 修改项");
        return false;
    }

    QString err;
    const int fd = openLookinSocket(udid, isSimulator, preferredEngine, &err);
    if (fd < 0) {
        if (errorOut) *errorOut = err;
        return false;
    }

    bool allOk = true;
    uint32_t tag = 10;
    @autoreleasepool {
        for (const LookinAttrEdit& edit : edits) {
            LookinAttributeModification* mod = [[LookinAttributeModification alloc] init];
            mod.targetOid = static_cast<unsigned long>(edit.targetOid);
            mod.setterString = edit.setterName.toNSString();

            if (edit.setterName == QStringLiteral("setText:")) {
                mod.value = edit.valueStr.toNSString();
            } else if (edit.setterName == QStringLiteral("setTextColor:") ||
                       edit.setterName == QStringLiteral("setLks_backgroundColor:")) {
                QString hex = edit.valueStr.trimmed();
                if (hex.startsWith(QLatin1Char('#'))) hex = hex.mid(1);
                if (hex.size() == 6) hex = QStringLiteral("FF") + hex;
                bool ok = false;
                const uint32_t argb = hex.toUInt(&ok, 16);
                if (!ok || hex.size() != 8) {
                    allOk = false;
                    err = QStringLiteral("无效颜色值: ") + edit.valueStr;
                    break;
                }
                const double a = ((argb >> 24) & 0xFF) / 255.0;
                const double r = ((argb >> 16) & 0xFF) / 255.0;
                const double g = ((argb >> 8) & 0xFF) / 255.0;
                const double b = (argb & 0xFF) / 255.0;
                mod.value = @[@(r), @(g), @(b), @(a)];
            } else if (edit.setterName == QStringLiteral("setLks_fontSize:") ||
                       edit.setterName == QStringLiteral("setOpacity:")) {
                mod.value = @(edit.valueStr.toDouble());
            } else if (edit.setterName == QStringLiteral("setHidden:")) {
                const bool hidden = (edit.valueStr.compare(QStringLiteral("true"), Qt::CaseInsensitive) == 0 ||
                                     edit.valueStr == QStringLiteral("1"));
                mod.value = @(hidden);
            } else {
                mod.value = edit.valueStr.toNSString();
            }

            const QByteArray payload = archiveLookinObject(mod);
            QByteArray resp;
            if (payload.isEmpty() || !peertalkRequest(fd, kTypeInbuiltAttrMod, tag++, payload, 2000, resp)) {
                allOk = false;
                err = QStringLiteral("Lookin 属性修改发送失败: ") + edit.setterName;
                break;
            }
        }
    }

    ::close(fd);
    if (!allOk && errorOut) *errorOut = err;
    return allOk;
}

QByteArray LookinProtocol::buildSyntheticTestHierarchyArchive() {
    @autoreleasepool {
        LookinAppInfo* app = [[LookinAppInfo alloc] init];
        app.appName = @"DemoApp";
        app.appBundleIdentifier = @"com.demo.lookin";
        app.screenWidth = 390.0;
        app.screenHeight = 844.0;
        app.screenScale = 3.0;

        LookinObject* winObj = [[LookinObject alloc] init];
        winObj.oid = 1001;
        winObj.rawClassName = @"UIWindow";
        winObj.memoryAddress = @"0x1001";

        LookinObject* vcObj = [[LookinObject alloc] init];
        vcObj.oid = 2001;
        vcObj.rawClassName = @"HomeViewController";

        LookinObject* scrollObj = [[LookinObject alloc] init];
        scrollObj.oid = 1002;
        scrollObj.rawClassName = @"UIScrollView";
        scrollObj.memoryAddress = @"0x1002";

        LookinObject* labelObj = [[LookinObject alloc] init];
        labelObj.oid = 1003;
        labelObj.rawClassName = @"UILabel";
        labelObj.memoryAddress = @"0x1003";
        LookinIvarTrace* trace = [[LookinIvarTrace alloc] init];
        trace.hostClassName = @"HomeViewController";
        trace.ivarName = @"_titleLabel";
        labelObj.ivarTraces = @[trace];

        LookinAttribute* textAttr = [[LookinAttribute alloc] init];
        textAttr.identifier = @"lb_t_t";
        textAttr.value = @"Hello Lookin";
        LookinAttributesSection* sec = [[LookinAttributesSection alloc] init];
        sec.identifier = @"text";
        sec.attributes = @[textAttr];
        LookinAttributesGroup* grp = [[LookinAttributesGroup alloc] init];
        grp.identifier = @"label";
        grp.attrSections = @[sec];

        LookinDisplayItem* labelItem = [[LookinDisplayItem alloc] init];
        labelItem.frame = CGRectMake(20, 150, 200, 40);
        labelItem.bounds = CGRectMake(0, 0, 200, 40);
        labelItem.alpha = 1.0f;
        labelItem.isHidden = NO;
        labelItem.viewObject = labelObj;
        labelItem.attributesGroupList = @[grp];

        // ScrollView at (0, 50) with contentOffset.y = 100 (bounds.origin = (0, 100))
        // Child label at frame (20, 150) should land at abs pt (20, 50 + 150 - 100 = 100) -> px (60, 300)
        LookinDisplayItem* scrollItem = [[LookinDisplayItem alloc] init];
        scrollItem.frame = CGRectMake(0, 50, 390, 700);
        scrollItem.bounds = CGRectMake(0, 100, 390, 700);
        scrollItem.alpha = 1.0f;
        scrollItem.isHidden = NO;
        scrollItem.viewObject = scrollObj;
        scrollItem.hostViewControllerObject = vcObj;
        scrollItem.subitems = @[labelItem];

        LookinDisplayItem* winItem = [[LookinDisplayItem alloc] init];
        winItem.frame = CGRectMake(0, 0, 390, 844);
        winItem.bounds = CGRectMake(0, 0, 390, 844);
        winItem.alpha = 1.0f;
        winItem.isHidden = NO;
        winItem.viewObject = winObj;
        winItem.subitems = @[scrollItem];

        LookinHierarchyInfo* info = [[LookinHierarchyInfo alloc] init];
        info.appInfo = app;
        info.displayItems = @[winItem];
        return archiveLookinObject(info);
    }
}

} // namespace dl
