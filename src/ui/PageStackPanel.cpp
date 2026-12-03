#include "ui/PageStackPanel.h"

#include "ui/ActionFeedback.h"
#include "ui/ThemeManager.h"

#include <QApplication>
#include <QClipboard>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QMenu>
#include <QSplitter>
#include <QTreeWidget>
#include <QVBoxLayout>

namespace dl {

PageStackPanel::PageStackPanel(QWidget* parent) : QWidget(parent) {
    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(8, 6, 8, 6);
    root->setSpacing(6);

    auto* bar = new QHBoxLayout();
    m_refreshBtn = new BusyButton(QStringLiteral("刷新页面栈"), this);
    m_refreshBtn->setProperty("role", QStringLiteral("accentSoft"));
    connect(m_refreshBtn, &QPushButton::clicked, this, &PageStackPanel::refreshRequested);

    m_summaryLabel = new QLabel(QStringLiteral("点击刷新获取当前 Task / Fragment / Window"), this);
    m_summaryLabel->setProperty("muted", true);
    m_summaryLabel->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);

    bar->addWidget(m_refreshBtn);
    bar->addWidget(m_summaryLabel, 1);
    root->addLayout(bar);

    // Local selection QSS required per Section 8.2 QSS rule #2
    const QString treeSelectionQss = QStringLiteral(
        "QTreeWidget::item:selected { background: palette(highlight); color: palette(highlighted-text); }");

    m_splitter = new QSplitter(Qt::Horizontal, this);
    m_splitter->setHandleWidth(4);

    m_tasksTree = new QTreeWidget(m_splitter);
    m_tasksTree->setHeaderLabels({QStringLiteral("Task / Activity"), QStringLiteral("状态 / 启动模式")});
    m_tasksTree->header()->setSectionResizeMode(0, QHeaderView::Stretch);
    m_tasksTree->setStyleSheet(treeSelectionQss);
    m_tasksTree->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(m_tasksTree, &QTreeWidget::customContextMenuRequested, this, [this](const QPoint& pos) {
        QTreeWidgetItem* item = m_tasksTree->itemAt(pos);
        if (!item) return;
        const QString pkg = item->data(0, Qt::UserRole).toString();
        const QString comp = item->data(0, Qt::UserRole + 1).toString();
        if (comp.isEmpty()) return;

        QMenu menu(this);
        menu.addAction(QStringLiteral("复制组件名"), [comp]() {
            QApplication::clipboard()->setText(comp);
        });
        if (m_device.platform == DevicePlatform::Android || m_device.platform == DevicePlatform::HarmonyNext) {
            menu.addAction(QStringLiteral("拉起此页面"), [this, pkg, comp]() {
                emit launchComponentRequested(pkg, comp);
            });
        }
        menu.exec(m_tasksTree->viewport()->mapToGlobal(pos));
    });

    m_fragmentsTree = new QTreeWidget(m_splitter);
    m_fragmentsTree->setHeaderLabels({QStringLiteral("Fragment 树"), QStringLiteral("状态 / Tag")});
    m_fragmentsTree->header()->setSectionResizeMode(0, QHeaderView::Stretch);
    m_fragmentsTree->setStyleSheet(treeSelectionQss);

    m_windowsTree = new QTreeWidget(m_splitter);
    m_windowsTree->setHeaderLabels({QStringLiteral("Window Z 序"), QStringLiteral("类型 / 绘制状态")});
    m_windowsTree->header()->setSectionResizeMode(0, QHeaderView::Stretch);
    m_windowsTree->setStyleSheet(treeSelectionQss);

    m_splitter->addWidget(m_tasksTree);
    m_splitter->addWidget(m_fragmentsTree);
    m_splitter->addWidget(m_windowsTree);
    m_splitter->setSizes({440, 360, 440});
    root->addWidget(m_splitter, 1);
}

void PageStackPanel::setDevice(const DeviceInfo& device) {
    m_device = device;
    const auto cap = device.capabilities();
    m_tasksTree->setHeaderLabels({QStringLiteral("Task / %1").arg(cap.pageTerm), QStringLiteral("状态 / 模式")});
    m_fragmentsTree->setVisible(cap.supportsFragmentTree);
}

void PageStackPanel::setLoading(bool loading) {
    m_refreshBtn->setBusy(loading, QStringLiteral("抓取中…"));
}

void PageStackPanel::clear() {
    m_tasksTree->clear();
    m_fragmentsTree->clear();
    m_windowsTree->clear();
    m_summaryLabel->setText(QStringLiteral("暂无页面栈数据"));
}

void PageStackPanel::addFragmentItems(QTreeWidgetItem* parent, const QVector<FragmentNodeInfo>& fragments) {
    for (const auto& f : fragments) {
        QString meta = f.state;
        if (!f.tag.isEmpty()) meta += QStringLiteral(" · ") + f.tag;
        if (f.isHidden) meta += QStringLiteral(" [Hidden]");
        auto* item = new QTreeWidgetItem({f.className, meta});
        if (f.isResumed) {
            item->setForeground(0, ThemeManager::instance().colors().accent);
        }
        if (parent) parent->addChild(item);
        else m_fragmentsTree->addTopLevelItem(item);
        addFragmentItems(item, f.children);
    }
}

void PageStackPanel::setSnapshot(const PageStackSnapshot& snap) {
    m_tasksTree->clear();
    m_fragmentsTree->clear();
    m_windowsTree->clear();

    const auto& c = ThemeManager::instance().colors();
    for (const auto& task : snap.tasks) {
        QString taskTitle = QStringLiteral("Task #%1").arg(task.taskId);
        if (!task.affinity.isEmpty()) taskTitle += QStringLiteral(" · ") + task.affinity;
        auto* tItem = new QTreeWidgetItem({taskTitle, task.isFocused ? QStringLiteral("FOCUSED") : QString()});
        if (task.isFocused) tItem->setForeground(0, c.accent);
        m_tasksTree->addTopLevelItem(tItem);

        for (const auto& act : task.activities) {
            QString detail = act.state;
            if (!act.launchMode.isEmpty()) {
                if (!detail.isEmpty()) detail += QStringLiteral(" · ");
                detail += act.launchMode;
            }
            if (act.hasExtras) detail += QStringLiteral(" [extras]");
            auto* aItem = new QTreeWidgetItem({act.shortName.isEmpty() ? act.className : act.shortName, detail});
            aItem->setToolTip(0, act.componentName);
            aItem->setData(0, Qt::UserRole, act.packageName);
            aItem->setData(0, Qt::UserRole + 1, act.componentName);
            if (act.isTopResumed || act.isFocused) {
                aItem->setForeground(0, c.success);
            }
            tItem->addChild(aItem);
        }
        tItem->setExpanded(true);
    }

    addFragmentItems(nullptr, snap.fragments);
    m_fragmentsTree->expandAll();

    for (const auto& win : snap.windows) {
        QString label = QStringLiteral("#%1 %2").arg(win.zOrder).arg(win.name);
        QString meta = win.typeName;
        if (!win.drawState.isEmpty()) meta += QStringLiteral(" · ") + win.drawState;
        if (win.isPopupOrDialog) meta += QStringLiteral(" [弹窗]");
        auto* wItem = new QTreeWidgetItem({label, meta});
        if (win.isFocused) wItem->setForeground(0, c.accent);
        else if (win.isPopupOrDialog) wItem->setForeground(0, c.warning);
        m_windowsTree->addTopLevelItem(wItem);
    }

    m_summaryLabel->setText(QStringLiteral("%1 · %2 Tasks · %3 Fragments · %4 Windows")
                                .arg(snap.sourcePlatform)
                                .arg(snap.tasks.size())
                                .arg(snap.fragments.size())
                                .arg(snap.windows.size()));
}

} // namespace dl
