#include "ui/EnvironmentCheckDialog.h"

#include "core/AppConfig.h"
#include "ui/ActionFeedback.h"
#include "ui/ThemeManager.h"

#include <QDialogButtonBox>
#include <QFileDialog>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QTableWidget>
#include <QVBoxLayout>

namespace dl {

EnvironmentCheckDialog::EnvironmentCheckDialog(const EnvironmentReport& initialReport, QWidget* parent)
    : QDialog(parent),
      m_report(initialReport) {
    setWindowTitle(QStringLiteral("DroidLens 运行环境检查"));
    resize(680, 480);

    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(16, 16, 16, 14);
    root->setSpacing(10);

    m_summaryLabel = new QLabel(this);
    m_summaryLabel->setWordWrap(true);
    root->addWidget(m_summaryLabel);

    m_table = new QTableWidget(0, 4, this);
    m_table->setHorizontalHeaderLabels({QStringLiteral("依赖项"), QStringLiteral("状态"),
                                        QStringLiteral("详情 / 路径"), QStringLiteral("修复指引")});
    m_table->verticalHeader()->setVisible(false);
    m_table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_table->setSelectionMode(QAbstractItemView::NoSelection);
    m_table->setShowGrid(false);
    m_table->horizontalHeader()->setSectionResizeMode(0, QHeaderView::ResizeToContents);
    m_table->horizontalHeader()->setSectionResizeMode(1, QHeaderView::ResizeToContents);
    m_table->horizontalHeader()->setSectionResizeMode(2, QHeaderView::Stretch);
    m_table->horizontalHeader()->setSectionResizeMode(3, QHeaderView::Stretch);
    root->addWidget(m_table, 1);

    auto* form = new QFormLayout();
    form->setSpacing(6);
    auto makePathRow = [&](const QString& val, const QString& title, QLineEdit*& editOut) {
        auto* row = new QWidget(this);
        auto* hl = new QHBoxLayout(row);
        hl->setContentsMargins(0, 0, 0, 0);
        editOut = new QLineEdit(val, row);
        auto* btn = new QPushButton(QStringLiteral("浏览…"), row);
        connect(btn, &QPushButton::clicked, this, [this, editOut, title]() { browseTool(editOut, title); });
        hl->addWidget(editOut, 1);
        hl->addWidget(btn);
        return row;
    };

    form->addRow(QStringLiteral("adb 路径"), makePathRow(AppConfig::instance().adbPath(), QStringLiteral("选择 adb"), m_adbEdit));
    form->addRow(QStringLiteral("scrcpy-server"), makePathRow(AppConfig::instance().scrcpyServerPath(), QStringLiteral("选择 scrcpy-server"), m_scrcpyEdit));
    form->addRow(QStringLiteral("hdc 路径"), makePathRow(AppConfig::instance().hdcPath(), QStringLiteral("选择 hdc"), m_hdcEdit));
    form->addRow(QStringLiteral("devicectl 路径"), makePathRow(AppConfig::instance().iosDevicectlPath(), QStringLiteral("选择 devicectl"), m_devicectlEdit));
    root->addLayout(form);

    auto* footer = new QHBoxLayout();
    m_restartAdbBtn = new BusyButton(QStringLiteral("重启 ADB 5037"), this);
    connect(m_restartAdbBtn, &QPushButton::clicked, this, [this]() {
        m_restartAdbBtn->setBusy(true, QStringLiteral("重启中…"));
        const QString adb = m_adbEdit->text().trimmed().isEmpty() ? m_report.adbPath : m_adbEdit->text().trimmed();
        runActionInBackground(
            this,
            [adb]() -> QPair<bool, QString> {
                QString err;
                const bool ok = EnvironmentChecker::restartAdbServer(adb, &err);
                return {ok, err};
            },
            [this](const QPair<bool, QString>& res) {
                m_restartAdbBtn->setBusy(false);
                if (!res.first) {
                    showActionError(this, QStringLiteral("重启 ADB 失败"), res.second);
                }
                recheck();
            });
    });

    auto* recheckBtn = new QPushButton(QStringLiteral("保存并重新检测"), this);
    connect(recheckBtn, &QPushButton::clicked, this, &EnvironmentCheckDialog::recheck);

    auto* closeBtn = new QPushButton(QStringLiteral("进入 DroidLens"), this);
    closeBtn->setProperty("role", QStringLiteral("accentSolid"));
    connect(closeBtn, &QPushButton::clicked, this, [this]() {
        AppConfig::instance().setAdbPath(m_adbEdit->text());
        AppConfig::instance().setScrcpyServerPath(m_scrcpyEdit->text());
        AppConfig::instance().setHdcPath(m_hdcEdit->text());
        AppConfig::instance().setIosDevicectlPath(m_devicectlEdit->text());
        AppConfig::instance().setFirstRunCheckCompleted(true);
        accept();
    });

    footer->addWidget(m_restartAdbBtn);
    footer->addWidget(recheckBtn);
    footer->addStretch(1);
    footer->addWidget(closeBtn);
    root->addLayout(footer);

    populateReport(initialReport);
}

void EnvironmentCheckDialog::browseTool(QLineEdit* targetEdit, const QString& title) {
    const QString path = QFileDialog::getOpenFileName(this, title, targetEdit->text());
    if (!path.isEmpty()) {
        targetEdit->setText(path);
    }
}

void EnvironmentCheckDialog::recheck() {
    AppConfig::instance().setAdbPath(m_adbEdit->text());
    AppConfig::instance().setScrcpyServerPath(m_scrcpyEdit->text());
    AppConfig::instance().setHdcPath(m_hdcEdit->text());
    AppConfig::instance().setIosDevicectlPath(m_devicectlEdit->text());
    m_report = EnvironmentChecker::runCheck();
    populateReport(m_report);
}

void EnvironmentCheckDialog::populateReport(const EnvironmentReport& report) {
    const auto& c = ThemeManager::instance().colors();
    m_table->setRowCount(0);

    for (const CheckItem& item : report.items) {
        const int row = m_table->rowCount();
        m_table->insertRow(row);

        QString statusText = QStringLiteral("正常");
        QColor statusCol = c.success;
        if (item.status == CheckStatus::Warning) {
            statusText = QStringLiteral("提示");
            statusCol = c.warning;
        } else if (item.status == CheckStatus::Missing) {
            statusText = item.required ? QStringLiteral("缺失（必需）") : QStringLiteral("缺失");
            statusCol = c.danger;
        }

        auto* tItem = new QTableWidgetItem(item.title);
        auto* sItem = new QTableWidgetItem(statusText);
        sItem->setForeground(statusCol);
        const QString detail = item.path.isEmpty() ? item.detail : (item.detail + QStringLiteral(" (") + item.path + QLatin1Char(')'));
        auto* dItem = new QTableWidgetItem(detail);
        dItem->setToolTip(detail);
        auto* hItem = new QTableWidgetItem(item.installHint);
        hItem->setToolTip(item.installHint);

        m_table->setItem(row, 0, tItem);
        m_table->setItem(row, 1, sItem);
        m_table->setItem(row, 2, dItem);
        m_table->setItem(row, 3, hItem);
    }

    if (report.hasMissingRequired()) {
        m_summaryLabel->setText(QStringLiteral("检测到必需依赖缺失，请先安装或手动指定路径后再继续（可至少配置 Android ADB、Harmony HDC 或 Xcode 工具之一）。"));
    } else if (report.hasWarningsOrMissing()) {
        m_summaryLabel->setText(QStringLiteral("核心环境已就绪，部分可选平台工具未检测到（不影响已安装平台的使用）。"));
    } else {
        m_summaryLabel->setText(QStringLiteral("所有多端调试依赖均已就绪！"));
    }
}

} // namespace dl
