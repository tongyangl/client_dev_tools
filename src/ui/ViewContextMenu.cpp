#include "ui/ViewContextMenu.h"

#include <QApplication>
#include <QClipboard>
#include <QMenu>

namespace dl {

void ViewContextMenu::exec(QWidget* parent,
                           const QPoint& globalPos,
                           const DeviceInfo& device,
                           const ViewTreeArena& arena,
                           uint32_t nodeId,
                           const ViewContextMenuCallbacks& cb) {
    const UiNode* node = arena.node(nodeId);
    if (!node) return;

    QMenu menu(parent);
    const auto cap = device.capabilities();

    auto copyText = [&](const QString& label, const QString& val) {
        if (val.isEmpty()) return;
        menu.addAction(label, [val, &cb]() {
            QApplication::clipboard()->setText(val);
            if (cb.showStatus) cb.showStatus(QStringLiteral("已复制: ") + val);
        });
    };

    copyText(QStringLiteral("复制 Resource ID"), node->resourceId);
    copyText(QStringLiteral("复制文本内容"), node->text);
    copyText(QStringLiteral("复制类名"), node->className);
    if (!node->bounds.isEmpty()) {
        const QString b = QStringLiteral("[%1,%2][%3,%4]")
                              .arg(node->bounds.left()).arg(node->bounds.top())
                              .arg(node->bounds.right() + 1).arg(node->bounds.bottom() + 1);
        copyText(QStringLiteral("复制坐标 Bounds"), b);
    }

    QMenu* locMenu = menu.addMenu(QStringLiteral("复制定位代码"));
    QString primaryCode, secondaryCode;
    switch (device.platform) {
    case DevicePlatform::Android:
        primaryCode = arena.generateUiAutomatorLocator(nodeId);
        secondaryCode = arena.generateEspressoLocator(nodeId);
        break;
    case DevicePlatform::HarmonyNext:
        primaryCode = arena.generateHypiumOnLocator(nodeId);
        secondaryCode = arena.generateHypiumByLocator(nodeId);
        break;
    case DevicePlatform::iOS:
        primaryCode = arena.generateXCUITestLocator(nodeId);
        secondaryCode = arena.generateNSPredicateLocator(nodeId);
        break;
    }
    locMenu->addAction(cap.primaryLocatorLabel, [primaryCode, &cb]() {
        QApplication::clipboard()->setText(primaryCode);
        if (cb.showStatus) cb.showStatus(QStringLiteral("已复制: ") + primaryCode);
    });
    locMenu->addAction(cap.secondaryLocatorLabel, [secondaryCode, &cb]() {
        QApplication::clipboard()->setText(secondaryCode);
        if (cb.showStatus) cb.showStatus(QStringLiteral("已复制: ") + secondaryCode);
    });

    menu.addSeparator();

    if (node->parent != kInvalidNode && cb.selectNode) {
        menu.addAction(QStringLiteral("选中父节点"), [pid = node->parent, &cb]() { cb.selectNode(pid); });
    }
    if (node->nextSibling != kInvalidNode && cb.selectNode) {
        menu.addAction(QStringLiteral("选中下一个同级节点"), [sid = node->nextSibling, &cb]() { cb.selectNode(sid); });
    }
    if (!node->shortClass.isEmpty() && cb.filterByClass) {
        menu.addAction(QStringLiteral("按同类筛选 (%1)").arg(node->shortClass),
                       [cls = node->shortClass, &cb]() { cb.filterByClass(cls); });
    }
    if (cb.startMeasureFromNode) {
        menu.addAction(QStringLiteral("以此控件为测距基准"), [nodeId, &cb]() { cb.startMeasureFromNode(nodeId); });
    }

    menu.addSeparator();

    if (!node->bounds.isEmpty() && cb.tapDeviceCenter) {
        menu.addAction(QStringLiteral("模拟点击控件中心"), [pt = node->bounds.center(), &cb]() {
            cb.tapDeviceCenter(pt);
        });
    }
    if (cb.cropScreenshot) {
        menu.addAction(QStringLiteral("截取控件图片到剪贴板"), [nodeId, &cb]() { cb.cropScreenshot(nodeId, false); });
        menu.addAction(QStringLiteral("保存控件截图到 Downloads"), [nodeId, &cb]() { cb.cropScreenshot(nodeId, true); });
    }

    const bool canQuickEdit = cap.supportsQuickHideView &&
                              ((device.platform == DevicePlatform::Android && arena.sourceEngine() == QStringLiteral("CodeLocator") && !node->memAddr.isEmpty()) ||
                               (device.platform == DevicePlatform::iOS && arena.sourceEngine() == QStringLiteral("Lookin") && (node->lookinViewOid != 0 || node->lookinLayerOid != 0)));
    if (canQuickEdit) {
        menu.addSeparator();
        const bool isHidden = !node->isVisible();
        if (cb.quickToggleHidden) {
            menu.addAction(isHidden ? QStringLiteral("运行时显示该控件") : QStringLiteral("运行时隐藏该控件"),
                           [nodeId, hide = !isHidden, &cb]() { cb.quickToggleHidden(nodeId, hide); });
        }
        if (cb.quickSetAlpha) {
            const float targetAlpha = (node->alpha > 0.6f) ? 0.35f : 1.0f;
            menu.addAction(node->alpha > 0.6f ? QStringLiteral("设为半透明 (0.35)") : QStringLiteral("恢复不透明 (1.0)"),
                           [nodeId, targetAlpha, &cb]() { cb.quickSetAlpha(nodeId, targetAlpha); });
        }
    }

    menu.exec(globalPos);
}

} // namespace dl
