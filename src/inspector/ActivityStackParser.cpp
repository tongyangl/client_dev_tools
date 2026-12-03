#include "inspector/ActivityStackParser.h"

#include <QHash>
#include <QRegularExpression>

#include <algorithm>

namespace dl {

QString ActivityStackParser::buildCombinedDumpsysCommand() {
    return QStringLiteral(
        "echo '%1'; dumpsys activity activities 2>/dev/null; "
        "echo '%2'; dumpsys activity top 2>/dev/null; "
        "echo '%3'; dumpsys window windows 2>/dev/null")
        .arg(QString::fromLatin1(kSectionActivities),
             QString::fromLatin1(kSectionTop),
             QString::fromLatin1(kSectionWindows));
}

QString ActivityStackParser::launchModeName(int mode) {
    switch (mode) {
    case 0: return QStringLiteral("standard");
    case 1: return QStringLiteral("singleTop");
    case 2: return QStringLiteral("singleTask");
    case 3: return QStringLiteral("singleInstance");
    case 4: return QStringLiteral("singleInstancePerTask");
    default: return QString::number(mode);
    }
}

QString ActivityStackParser::fragmentStateName(int stateCode) {
    switch (stateCode) {
    case -1: return QStringLiteral("INITIALIZING");
    case 0:  return QStringLiteral("ATTACHED");
    case 1:  return QStringLiteral("CREATED");
    case 2:  return QStringLiteral("VIEW_CREATED");
    case 3:  return QStringLiteral("AWAITING_EXIT_EFFECTS");
    case 4:  return QStringLiteral("ACTIVITY_CREATED");
    case 5:  return QStringLiteral("STARTED");
    case 6:  return QStringLiteral("AWAITING_ENTER_EFFECTS");
    case 7:  return QStringLiteral("RESUMED");
    default: return QStringLiteral("STATE_%1").arg(stateCode);
    }
}

namespace {

QString normalizeComponentClass(const QString& pkg, const QString& cls) {
    if (cls.startsWith(QLatin1Char('.'))) {
        return pkg + cls;
    }
    return cls;
}

QString shortClassName(const QString& cls) {
    const qsizetype dot = cls.lastIndexOf(QLatin1Char('.'));
    return dot >= 0 ? cls.mid(dot + 1) : cls;
}

void parseTasksSection(const QString& text, PageStackSnapshot& snap) {
    const QStringList lines = text.split(QLatin1Char('\n'));

    static const QRegularExpression topResumedRe(
        QStringLiteral(R"((?:topResumedActivity|mResumedActivity).*?([a-zA-Z0-9_.-]+)/([a-zA-Z0-9_.$]+))"));
    static const QRegularExpression taskRe(
        QStringLiteral(R"(Task\{[0-9a-fA-F]+\s+#(\d+)\s+([^}]*)\})"));
    static const QRegularExpression taskIdAltRe(
        QStringLiteral(R"(Task id #(\d+))"));
    static const QRegularExpression histRecordRe(
        QStringLiteral(R"(Hist\s+#\d+:\s+ActivityRecord\{[0-9a-fA-F]+\s+u\d+\s+([a-zA-Z0-9_.-]+)/([a-zA-Z0-9_.$]+))"));
    static const QRegularExpression launchModeRe(QStringLiteral(R"(launchMode=(\d+))"));
    static const QRegularExpression stateRe(QStringLiteral(R"(state=([A-Z_]+))"));
    static const QRegularExpression actActionRe(QStringLiteral(R"(act=([^\s}]+))"));
    static const QRegularExpression actDataRe(QStringLiteral(R"(dat=([^\s}]+))"));

    QString topResumedComp;
    for (const QString& line : lines) {
        const auto m = topResumedRe.match(line);
        if (m.hasMatch()) {
            const QString pkg = m.captured(1);
            const QString cls = normalizeComponentClass(pkg, m.captured(2));
            topResumedComp = pkg + QLatin1Char('/') + cls;
            if (snap.focusedPackage.isEmpty()) {
                snap.focusedPackage = pkg;
                snap.focusedActivity = cls;
            }
            break;
        }
    }

    QHash<int, int> taskIdxById;
    int currentTaskIdx = -1;
    int currentActIdx = -1;

    for (const QString& line : lines) {
        const auto tm = taskRe.match(line);
        const auto tmAlt = tm.hasMatch() ? QRegularExpressionMatch() : taskIdAltRe.match(line);
        if (tm.hasMatch() || tmAlt.hasMatch()) {
            const int tid = (tm.hasMatch() ? tm.captured(1) : tmAlt.captured(1)).toInt();
            if (!taskIdxById.contains(tid)) {
                ActivityTaskInfo task;
                task.taskId = tid;
                if (tm.hasMatch()) {
                    const QString meta = tm.captured(2);
                    static const QRegularExpression affRe(QStringLiteral(R"(A=[^:\s]+:([^\s]+))"));
                    const auto am = affRe.match(meta);
                    if (am.hasMatch()) task.affinity = am.captured(1);
                }
                taskIdxById.insert(tid, snap.tasks.size());
                snap.tasks.push_back(std::move(task));
            }
            currentTaskIdx = taskIdxById.value(tid);
            currentActIdx = -1;
            if (line.contains(QStringLiteral("visible=true")) || line.contains(QStringLiteral("isVisible=true"))) {
                snap.tasks[currentTaskIdx].isVisible = true;
            }
            continue;
        }

        const auto hm = histRecordRe.match(line);
        if (hm.hasMatch()) {
            if (currentTaskIdx < 0) {
                ActivityTaskInfo defTask;
                defTask.taskId = 0;
                currentTaskIdx = snap.tasks.size();
                snap.tasks.push_back(std::move(defTask));
            }
            ActivityRecordInfo rec;
            rec.packageName = hm.captured(1);
            rec.className = normalizeComponentClass(rec.packageName, hm.captured(2));
            rec.shortName = shortClassName(rec.className);
            rec.componentName = rec.packageName + QLatin1Char('/') + rec.className;
            rec.taskId = snap.tasks[currentTaskIdx].taskId;
            rec.isTopResumed = (!topResumedComp.isEmpty() && rec.componentName == topResumedComp);
            rec.isFocused = rec.isTopResumed;
            if (rec.isFocused) {
                snap.tasks[currentTaskIdx].isFocused = true;
                snap.tasks[currentTaskIdx].isVisible = true;
            }
            currentActIdx = snap.tasks[currentTaskIdx].activities.size();
            snap.tasks[currentTaskIdx].activities.push_back(std::move(rec));
            continue;
        }

        if (currentTaskIdx >= 0 && currentActIdx >= 0) {
            ActivityRecordInfo& rec = snap.tasks[currentTaskIdx].activities[currentActIdx];
            const auto lmm = launchModeRe.match(line);
            if (lmm.hasMatch()) {
                rec.launchMode = ActivityStackParser::launchModeName(lmm.captured(1).toInt());
            }
            const auto sm = stateRe.match(line);
            if (sm.hasMatch()) {
                rec.state = sm.captured(1);
                if (rec.state == QStringLiteral("RESUMED")) {
                    rec.isFocused = true;
                    snap.tasks[currentTaskIdx].isVisible = true;
                }
            }
            const auto actM = actActionRe.match(line);
            if (actM.hasMatch()) rec.intentAction = actM.captured(1);
            const auto datM = actDataRe.match(line);
            if (datM.hasMatch()) rec.intentData = datM.captured(1);
            if (line.contains(QStringLiteral("has extras")) || line.contains(QStringLiteral("(has extras)"))) {
                rec.hasExtras = true;
            }
        }
    }

    // Remove empty tasks and sort focused/visible first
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

void parseFragmentsSection(const QString& text, PageStackSnapshot& snap) {
    const QStringList lines = text.split(QLatin1Char('\n'));

    static const QRegularExpression fragEntryRe(
        QStringLiteral(R"(^(\s*)#\d+:\s+([A-Za-z0-9_.$]+)\{([0-9a-fA-F]+)\}(?:\s*\(([^)]*)\))?)"));
    static const QRegularExpression mStateRe(QStringLiteral(R"(mState=(-?\d+))"));
    static const QRegularExpression mTagRe(QStringLiteral(R"(mTag=([^\s]+))"));
    static const QRegularExpression mContainerRe(QStringLiteral(R"(mContainerId=([^\s]+))"));

    struct FlatFrag {
        int indent = 0;
        FragmentNodeInfo info;
    };

    QVector<FlatFrag> stack;
    QVector<FragmentNodeInfo> roots;

    auto flushHigherOrEqual = [&](int indent) {
        while (!stack.empty() && stack.back().indent >= indent) {
            FragmentNodeInfo done = std::move(stack.back().info);
            stack.pop_back();
            if (!stack.empty()) {
                stack.back().info.children.push_back(std::move(done));
            } else {
                roots.push_back(std::move(done));
            }
        }
    };

    bool inFragmentsBlock = false;
    bool inAddedList = false;
    int blockBaseIndent = -1;

    for (const QString& line : lines) {
        const QString trimmed = line.trimmed();
        if (trimmed.isEmpty()) continue;

        int indent = 0;
        while (indent < line.size() && line.at(indent) == QLatin1Char(' ')) ++indent;

        if (trimmed.startsWith(QStringLiteral("Active Fragments:"))) {
            inFragmentsBlock = true;
            inAddedList = false;
            if (blockBaseIndent < 0) blockBaseIndent = indent;
            continue;
        }
        if (trimmed.startsWith(QStringLiteral("Added Fragments:"))) {
            inFragmentsBlock = true;
            inAddedList = true;
            continue;
        }
        if (trimmed.startsWith(QStringLiteral("Child FragmentManager"))) {
            inFragmentsBlock = true;
            inAddedList = false;
            continue;
        }
        if (trimmed.startsWith(QStringLiteral("View Hierarchy:")) ||
            trimmed.startsWith(QStringLiteral("Looper "))) {
            inFragmentsBlock = false;
            continue;
        }

        if (!inFragmentsBlock) continue;

        const auto m = fragEntryRe.match(line);
        if (m.hasMatch()) {
            const int fIndent = m.captured(1).size();
            const QString cls = m.captured(2);
            const QString idHex = m.captured(3);
            const QString paren = m.captured(4);

            if (inAddedList) {
                // Mark matching active fragment as added if already parsed
                auto markAdded = [&](auto&& self, QVector<FragmentNodeInfo>& list) -> bool {
                    for (auto& f : list) {
                        if (f.idHex == idHex) {
                            f.isAdded = true;
                            return true;
                        }
                        if (self(self, f.children)) return true;
                    }
                    return false;
                };
                bool found = markAdded(markAdded, roots);
                if (!found) {
                    for (auto& sf : stack) {
                        if (sf.info.idHex == idHex) {
                            sf.info.isAdded = true;
                            found = true;
                            break;
                        }
                    }
                }
                continue;
            }

            flushHigherOrEqual(fIndent);

            FragmentNodeInfo info;
            info.className = cls;
            info.idHex = idHex;
            if (paren.contains(QStringLiteral("tag="))) {
                static const QRegularExpression pTag(QStringLiteral(R"(tag=([^\s,)]+))"));
                const auto pm = pTag.match(paren);
                if (pm.hasMatch()) info.tag = pm.captured(1);
            }
            stack.push_back({fIndent, std::move(info)});
            continue;
        }

        if (!stack.empty() && !inAddedList) {
            FragmentNodeInfo& cur = stack.back().info;
            const auto sm = mStateRe.match(line);
            if (sm.hasMatch()) {
                cur.stateCode = sm.captured(1).toInt();
                cur.state = ActivityStackParser::fragmentStateName(cur.stateCode);
                cur.isResumed = (cur.stateCode >= 7);
            }
            const auto tm = mTagRe.match(line);
            if (tm.hasMatch() && tm.captured(1) != QStringLiteral("null")) {
                cur.tag = tm.captured(1);
            }
            const auto cm = mContainerRe.match(line);
            if (cm.hasMatch()) {
                cur.containerId = cm.captured(1);
            }
            if (line.contains(QStringLiteral("mAdded=true"))) cur.isAdded = true;
            if (line.contains(QStringLiteral("mHidden=true"))) cur.isHidden = true;
        }
    }

    flushHigherOrEqual(-1);
    snap.fragments = std::move(roots);
}

void parseWindowsSection(const QString& text, PageStackSnapshot& snap) {
    const QStringList lines = text.split(QLatin1Char('\n'));

    static const QRegularExpression focusRe(
        QStringLiteral(R"(mCurrentFocus=Window\{[0-9a-fA-F]+\s+u\d+\s+([^}]+)\})"));
    static const QRegularExpression winRe(
        QStringLiteral(R"(^\s*Window\s+#(\d+)\s+Window\{[0-9a-fA-F]+\s+u\d+\s+([^}]+)\}:)"));
    static const QRegularExpression pkgRe(QStringLiteral(R"(package=([^\s]+))"));
    static const QRegularExpression tyRe(QStringLiteral(R"(ty=([A-Z0-9_]+)(?:\((\d+)\))?)"));
    static const QRegularExpression drawRe(QStringLiteral(R"(mDrawState=([A-Z_]+))"));
    static const QRegularExpression frameRe(
        QStringLiteral(R"((?:mFrame|frame)=\[(-?\d+),(-?\d+)\]\[(-?\d+),(-?\d+)\])"));

    for (const QString& line : lines) {
        const auto fm = focusRe.match(line);
        if (fm.hasMatch()) {
            snap.focusedWindow = fm.captured(1).trimmed();
            break;
        }
    }

    int curIdx = -1;
    for (const QString& line : lines) {
        const auto wm = winRe.match(line);
        if (wm.hasMatch()) {
            WindowLayerInfo w;
            w.zOrder = wm.captured(1).toInt();
            w.name = wm.captured(2).trimmed();
            w.isFocused = (!snap.focusedWindow.isEmpty() && w.name == snap.focusedWindow);
            curIdx = snap.windows.size();
            snap.windows.push_back(std::move(w));
            continue;
        }
        if (curIdx < 0) continue;

        WindowLayerInfo& w = snap.windows[curIdx];
        const auto pm = pkgRe.match(line);
        if (pm.hasMatch() && w.packageName.isEmpty()) {
            w.packageName = pm.captured(1);
        }
        const auto tym = tyRe.match(line);
        if (tym.hasMatch()) {
            w.typeName = tym.captured(1);
            if (!tym.captured(2).isEmpty()) w.typeCode = tym.captured(2).toInt();
            const QString upper = w.typeName.toUpper();
            if (upper.contains(QStringLiteral("DIALOG")) ||
                upper.contains(QStringLiteral("POPUP")) ||
                upper.contains(QStringLiteral("TOAST")) ||
                upper.contains(QStringLiteral("OVERLAY")) ||
                upper.contains(QStringLiteral("SUB_PANEL")) ||
                (w.typeCode >= 1000 && w.typeCode < 2000)) {
                w.isPopupOrDialog = true;
            }
        }
        const auto dm = drawRe.match(line);
        if (dm.hasMatch()) {
            w.drawState = dm.captured(1);
            w.isVisible = (w.drawState == QStringLiteral("HAS_DRAWN"));
        }
        const auto frm = frameRe.match(line);
        if (frm.hasMatch() && w.frame.isEmpty()) {
            const int l = frm.captured(1).toInt();
            const int t = frm.captured(2).toInt();
            const int r = frm.captured(3).toInt();
            const int b = frm.captured(4).toInt();
            if (r > l && b > t) {
                w.frame = QRect(QPoint(l, t), QPoint(r - 1, b - 1));
            }
        }
        if (w.name.contains(QStringLiteral("PopupWindow"), Qt::CaseInsensitive) ||
            w.name.contains(QStringLiteral("Dialog"), Qt::CaseInsensitive) ||
            w.name.contains(QStringLiteral("Toast"), Qt::CaseInsensitive)) {
            w.isPopupOrDialog = true;
        }
    }
}

} // namespace

PageStackSnapshot ActivityStackParser::parseCombinedDump(const QString& rawOutput) {
    PageStackSnapshot snap;
    snap.sourcePlatform = QStringLiteral("Android");

    const QString secAct = QString::fromLatin1(kSectionActivities);
    const QString secTop = QString::fromLatin1(kSectionTop);
    const QString secWin = QString::fromLatin1(kSectionWindows);

    const qsizetype idxAct = rawOutput.indexOf(secAct);
    const qsizetype idxTop = rawOutput.indexOf(secTop);
    const qsizetype idxWin = rawOutput.indexOf(secWin);

    QString actText, topText, winText;
    if (idxAct >= 0) {
        const qsizetype start = idxAct + secAct.size();
        const qsizetype end = idxTop > start ? idxTop : (idxWin > start ? idxWin : rawOutput.size());
        actText = rawOutput.mid(start, end - start);
    }
    if (idxTop >= 0) {
        const qsizetype start = idxTop + secTop.size();
        const qsizetype end = idxWin > start ? idxWin : rawOutput.size();
        topText = rawOutput.mid(start, end - start);
    }
    if (idxWin >= 0) {
        const qsizetype start = idxWin + secWin.size();
        winText = rawOutput.mid(start);
    }

    if (!actText.isEmpty()) parseTasksSection(actText, snap);
    if (!topText.isEmpty()) parseFragmentsSection(topText, snap);
    if (!winText.isEmpty()) parseWindowsSection(winText, snap);

    return snap;
}

} // namespace dl
