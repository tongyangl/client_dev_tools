#include "hdc/HarmonyStackParser.h"

#include <QRegularExpression>

#include <algorithm>

namespace dl {

QString HarmonyStackParser::buildCombinedCommand() {
    return QStringLiteral(
        "echo '%1'; "
        "out=$(hidumper -s AbilityManagerService -a '-l' 2>/dev/null); "
        "if [ -n \"$out\" ]; then printf '%s\\n' \"$out\"; "
        "else hidumper -s AbilityManagerService -a '-a' 2>/dev/null; fi; "
        "echo '%2'; "
        "hidumper -s WindowManagerService -a '-a' 2>/dev/null")
        .arg(QString::fromLatin1(kSectionAbilities),
             QString::fromLatin1(kSectionWindows));
}

namespace {

bool isHarmonyPopupWindowType(int typeCode, const QString& name) {
    if ((typeCode >= 1000 && typeCode <= 1999) ||
        typeCode == 2106 || typeCode == 2107 || typeCode == 2120) {
        return true;
    }
    const QString lower = name.toLower();
    return lower.contains(QStringLiteral("dialog")) ||
           lower.contains(QStringLiteral("popup")) ||
           lower.contains(QStringLiteral("toast")) ||
           lower.contains(QStringLiteral("float"));
}

void parseAbilities(const QString& text, PageStackSnapshot& snap) {
    const QStringList lines = text.split(QLatin1Char('\n'));

    static const QRegularExpression missionRe(QStringLiteral(R"(Mission\s+ID\s*#(\d+))"), QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression appNameRe(QStringLiteral(R"(app\s+name\s*\[([^\]]+)\])"), QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression mainNameRe(QStringLiteral(R"(main\s+name\s*\[([^\]]+)\])"), QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression bundleRe(QStringLiteral(R"(bundle\s+name\s*\[([^\]]+)\])"), QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression stateRe(QStringLiteral(R"(state\s*#([A-Z_]+))"), QRegularExpression::CaseInsensitiveOption);

    int curTaskIdx = -1;
    int curActIdx = -1;

    for (const QString& line : lines) {
        const auto mm = missionRe.match(line);
        if (mm.hasMatch()) {
            ActivityTaskInfo task;
            task.taskId = mm.captured(1).toInt();
            curTaskIdx = snap.tasks.size();
            snap.tasks.push_back(std::move(task));
            curActIdx = -1;
            continue;
        }

        if (line.contains(QStringLiteral("AbilityRecord ID"), Qt::CaseInsensitive)) {
            if (curTaskIdx < 0) {
                ActivityTaskInfo defTask;
                defTask.taskId = 0;
                curTaskIdx = snap.tasks.size();
                snap.tasks.push_back(std::move(defTask));
            }
            ActivityRecordInfo rec;
            rec.taskId = snap.tasks[curTaskIdx].taskId;
            curActIdx = snap.tasks[curTaskIdx].activities.size();
            snap.tasks[curTaskIdx].activities.push_back(std::move(rec));
            continue;
        }

        if (curTaskIdx >= 0 && curActIdx >= 0) {
            auto& rec = snap.tasks[curTaskIdx].activities[curActIdx];
            const auto am = appNameRe.match(line);
            if (am.hasMatch() && rec.packageName.isEmpty()) rec.packageName = am.captured(1).trimmed();
            const auto bm = bundleRe.match(line);
            if (bm.hasMatch()) rec.packageName = bm.captured(1).trimmed();
            const auto mnm = mainNameRe.match(line);
            if (mnm.hasMatch()) {
                rec.className = mnm.captured(1).trimmed();
                rec.shortName = rec.className;
            }
            const auto sm = stateRe.match(line);
            if (sm.hasMatch()) {
                rec.state = sm.captured(1).trimmed();
                if (rec.state == QStringLiteral("FOREGROUND") || rec.state == QStringLiteral("ACTIVE")) {
                    rec.isFocused = true;
                    rec.isTopResumed = true;
                    snap.tasks[curTaskIdx].isFocused = true;
                    snap.tasks[curTaskIdx].isVisible = true;
                    if (snap.focusedPackage.isEmpty()) {
                        snap.focusedPackage = rec.packageName;
                        snap.focusedActivity = rec.className;
                    }
                }
            }
            if (!rec.packageName.isEmpty() && !rec.className.isEmpty()) {
                rec.componentName = rec.packageName + QLatin1Char('/') + rec.className;
            }
        }
    }

    snap.tasks.erase(std::remove_if(snap.tasks.begin(), snap.tasks.end(),
                                    [](const ActivityTaskInfo& t) { return t.activities.isEmpty(); }),
                     snap.tasks.end());
    std::stable_sort(snap.tasks.begin(), snap.tasks.end(),
                     [](const ActivityTaskInfo& a, const ActivityTaskInfo& b) {
                         if (a.isFocused != b.isFocused) return a.isFocused;
                         if (a.isVisible != b.isVisible) return a.isVisible;
                         return false;
                     });
}

void parseWindows(const QString& text, PageStackSnapshot& snap) {
    const QStringList lines = text.split(QLatin1Char('\n'));

    static const QRegularExpression focusWinRe(
        QStringLiteral(R"(Focus\s+window\s*[:=]\s*(\d+))"), QRegularExpression::CaseInsensitiveOption);
    // Standard WindowManagerService table row:
    // WindowName DisplayId WinId Type Mode Flag ZOrd Orientation [ x y w h ]
    static const QRegularExpression rowRe(QStringLiteral(
        R"(^\s*(\S+)\s+(\d+)\s+(\d+)\s+(\d+)\s+\d+\s+\d+\s+(\d+)\s+\d+\s+\[\s*(-?\d+)\s+(-?\d+)\s+(\d+)\s+(\d+)\s*\])"));

    int focusWinId = -1;
    for (const QString& line : lines) {
        const auto fm = focusWinRe.match(line);
        if (fm.hasMatch()) {
            focusWinId = fm.captured(1).toInt();
            break;
        }
    }

    for (const QString& line : lines) {
        const auto rm = rowRe.match(line);
        if (!rm.hasMatch()) continue;

        WindowLayerInfo w;
        w.name = rm.captured(1).trimmed();
        const int winId = rm.captured(3).toInt();
        w.typeCode = rm.captured(4).toInt();
        w.typeName = QStringLiteral("type=%1 (id=%2)").arg(w.typeCode).arg(winId);
        w.zOrder = rm.captured(5).toInt();

        const int x = rm.captured(6).toInt();
        const int y = rm.captured(7).toInt();
        const int width = rm.captured(8).toInt();
        const int height = rm.captured(9).toInt();
        if (width > 0 && height > 0) {
            w.frame = QRect(QPoint(x, y), QPoint(x + width - 1, y + height - 1));
        }

        w.isFocused = (focusWinId >= 0 && winId == focusWinId);
        w.isVisible = !w.frame.isEmpty();
        w.isPopupOrDialog = isHarmonyPopupWindowType(w.typeCode, w.name);
        if (w.isFocused) {
            snap.focusedWindow = w.name;
        }
        snap.windows.push_back(std::move(w));
    }

    std::stable_sort(snap.windows.begin(), snap.windows.end(),
                     [](const WindowLayerInfo& a, const WindowLayerInfo& b) {
                         return a.zOrder > b.zOrder;
                     });
}

} // namespace

PageStackSnapshot HarmonyStackParser::parseCombinedDump(const QString& rawOutput) {
    PageStackSnapshot snap;
    snap.sourcePlatform = QStringLiteral("HarmonyOS NEXT");

    const QString secAb = QString::fromLatin1(kSectionAbilities);
    const QString secWin = QString::fromLatin1(kSectionWindows);
    const qsizetype idxAb = rawOutput.indexOf(secAb);
    const qsizetype idxWin = rawOutput.indexOf(secWin);

    QString abText, winText;
    if (idxAb >= 0) {
        const qsizetype start = idxAb + secAb.size();
        const qsizetype end = idxWin > start ? idxWin : rawOutput.size();
        abText = rawOutput.mid(start, end - start);
    }
    if (idxWin >= 0) {
        winText = rawOutput.mid(idxWin + secWin.size());
    }

    if (!abText.isEmpty()) parseAbilities(abText, snap);
    if (!winText.isEmpty()) parseWindows(winText, snap);
    return snap;
}

} // namespace dl
