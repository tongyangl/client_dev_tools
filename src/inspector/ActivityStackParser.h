#pragma once

#include <QRect>
#include <QString>
#include <QVector>

namespace dl {

struct ActivityRecordInfo {
    QString packageName;
    QString className;
    QString shortName;
    QString componentName;
    QString state;
    QString launchMode;
    QString intentAction;
    QString intentData;
    bool hasExtras = false;
    bool isTopResumed = false;
    bool isFocused = false;
    int taskId = -1;
};

struct ActivityTaskInfo {
    int taskId = -1;
    QString affinity;
    QString realActivity;
    bool isVisible = false;
    bool isFocused = false;
    QVector<ActivityRecordInfo> activities;
};

struct FragmentNodeInfo {
    QString className;
    QString tag;
    QString idHex;
    QString state;
    int stateCode = -1;
    bool isAdded = false;
    bool isHidden = false;
    bool isResumed = false;
    QString containerId;
    QVector<FragmentNodeInfo> children;
};

struct WindowLayerInfo {
    int zOrder = 0;
    QString name;
    QString packageName;
    QString typeName;
    int typeCode = 0;
    QString drawState;
    QRect frame;
    bool isFocused = false;
    bool isVisible = true;
    bool isPopupOrDialog = false;
};

struct PageStackSnapshot {
    QString sourcePlatform;
    QString focusedPackage;
    QString focusedActivity;
    QString focusedWindow;
    QVector<ActivityTaskInfo> tasks;
    QVector<FragmentNodeInfo> fragments;
    QVector<WindowLayerInfo> windows;
};

class ActivityStackParser {
public:
    static constexpr const char* kSectionActivities = "===DL_SECTION_ACTIVITIES===";
    static constexpr const char* kSectionTop = "===DL_SECTION_TOP===";
    static constexpr const char* kSectionWindows = "===DL_SECTION_WINDOWS===";

    static QString buildCombinedDumpsysCommand();
    static PageStackSnapshot parseCombinedDump(const QString& rawOutput);

    static QString launchModeName(int mode);
    static QString fragmentStateName(int stateCode);
};

} // namespace dl
