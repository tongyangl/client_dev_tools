#pragma once

#include "inspector/ActivityStackParser.h"
#include "inspector/ViewTreeArena.h"

#include <QByteArray>
#include <QString>
#include <QVector>

#include <cstdint>

namespace dl {

struct LookinAttrEdit {
    uint64_t targetOid = 0; // lookinViewOid or lookinLayerOid
    QString setterName;     // setText: / setTextColor: / setLks_fontSize: / setLks_backgroundColor: / setOpacity: / setHidden:
    QString valueStr;       // text / #AARRGGBB / float / "true"/"false"
};

struct LookinGrabResult {
    bool ok = false;
    std::shared_ptr<ViewTreeArena> arena;
    PageStackSnapshot pageStack;
    QString bundleId;
    QString appName;
    QSize screenPixelSize;
    int densityDpi = 480;
    QString error;
};

struct LookinPortConflict {
    bool found = false;
    int pid = 0;
    uint16_t port = 0;
    QString processName;
};

class LookinProtocol {
public:
    static constexpr uint32_t kPeertalkVersion = 1;
    static constexpr uint32_t kMaxPeertalkPayload = 64 * 1024 * 1024;
    static constexpr int kMaxDetailNodes = 140;
    static constexpr int kDetailBudgetMs = 2600;

    static constexpr uint32_t kTypePing = 200;
    static constexpr uint32_t kTypeApp = 201;
    static constexpr uint32_t kTypeHierarchy = 202;
    static constexpr uint32_t kTypeHierarchyDetails = 203;
    static constexpr uint32_t kTypeInbuiltAttrMod = 204;
    static constexpr uint32_t kTypeAllAttrGroups = 210;

    static QByteArray encodePeertalkFrame(uint32_t type, uint32_t tag, const QByteArray& payload);
    static bool parsePeertalkHeader(const QByteArray& raw16,
                                    uint32_t& version,
                                    uint32_t& type,
                                    uint32_t& tag,
                                    uint32_t& payloadSize);

    static bool parseArchivedHierarchyInfo(const QByteArray& archiveData,
                                           ViewTreeArena& arena,
                                           PageStackSnapshot* pageStackOut = nullptr,
                                           QString* bundleIdOut = nullptr,
                                           QSize* screenPixelSizeOut = nullptr,
                                           int* densityDpiOut = nullptr,
                                           QString* errorOut = nullptr);

    static LookinPortConflict diagnoseLocalPortConflict(uint16_t startPort = 47164, uint16_t endPort = 47169);
    static QString formatPortConflictMessage(const LookinPortConflict& conflict);

    // Full network workflows (blocking, call from worker thread)
    static LookinGrabResult grabHierarchy(const QString& udid, bool isSimulator, const QString& preferredEngine);
    static bool applyRuntimeEdits(const QString& udid, bool isSimulator, const QString& preferredEngine,
                                  const QVector<LookinAttrEdit>& edits, QString* errorOut = nullptr);

    // Helper for unit testing full NSKeyedArchiver round-trip (with UIScrollView contentOffset + VC + Window)
    static QByteArray buildSyntheticTestHierarchyArchive();
};

} // namespace dl
