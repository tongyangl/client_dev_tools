#include "ui/UpdateController.h"

#include "core/AppConfig.h"
#include "core/BuildConfig.h"
#include "ui/ActionFeedback.h"
#include "ui/UpdateDialog.h"

#include <QCheckBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QLabel>
#include <QLineEdit>
#include <QMainWindow>
#include <QMenu>
#include <QMenuBar>
#include <QMessageBox>
#include <QTimer>
#include <QVBoxLayout>

namespace dl {

UpdateController::UpdateController(QMainWindow* mainWindow)
    : QObject(mainWindow),
      m_window(mainWindow),
      m_service(new UpdateService(this)) {
    if (m_window && m_window->menuBar()) {
        QMenu* helpMenu = m_window->menuBar()->addMenu(QStringLiteral("帮助"));
        helpMenu->addAction(QStringLiteral("检查更新…"), this, &UpdateController::checkManually);
        helpMenu->addAction(QStringLiteral("更新设置…"), this, &UpdateController::openSettingsDialog);
        helpMenu->addSeparator();
        helpMenu->addAction(QStringLiteral("关于 DroidLens %1").arg(QString::fromLatin1(dl::build::version)),
                            this, [this]() {
                                QMessageBox::about(
                                    m_window, QStringLiteral("关于 DroidLens"),
                                    QStringLiteral("DroidLens %1\nmacOS 原生多端（Android / HarmonyOS NEXT / iOS）移动调试伴侣")
                                        .arg(QString::fromLatin1(dl::build::version)));
                            });
    }

    connect(m_service, &UpdateService::updateAvailable, this, [this](const UpdateRelease& release) {
        m_manualCheck = false;
        auto* dlg = new UpdateDialog(release, m_service, m_window);
        dlg->setAttribute(Qt::WA_DeleteOnClose);
        dlg->show();
    });

    connect(m_service, &UpdateService::upToDate, this, [this](const QString& curVer) {
        if (!m_manualCheck) return;
        m_manualCheck = false;
        QMessageBox::information(m_window, QStringLiteral("已是最新版本"),
                                 QStringLiteral("当前 DroidLens %1 已经是最新版本。").arg(curVer));
    });

    connect(m_service, &UpdateService::checkFailed, this, [this](const QString& reason) {
        if (!m_manualCheck) return;
        m_manualCheck = false;
        showActionError(m_window, QStringLiteral("检查更新失败"), reason);
    });
}

void UpdateController::scheduleStartupCheck() {
    if (!AppConfig::instance().checkUpdatesOnStartup()) return;
    if (UpdateService::resolveFeedUrl().isEmpty()) return;

    QTimer::singleShot(2000, this, [this]() {
        if (UpdateService::resolveFeedUrl().isEmpty()) return;
        m_manualCheck = false;
        m_service->checkForUpdates();
    });
}

void UpdateController::checkManually() {
    if (UpdateService::resolveFeedUrl().isEmpty()) {
        openSettingsDialog();
        if (UpdateService::resolveFeedUrl().isEmpty()) return;
    }
    m_manualCheck = true;
    m_service->checkForUpdates();
}

void UpdateController::openSettingsDialog() {
    QDialog dlg(m_window);
    dlg.setWindowTitle(QStringLiteral("更新设置"));
    dlg.resize(480, 180);

    auto* root = new QVBoxLayout(&dlg);
    auto* form = new QFormLayout();

    auto* feedEdit = new QLineEdit(AppConfig::instance().updateFeedUrl(), &dlg);
    feedEdit->setPlaceholderText(QStringLiteral("https://example.com/updates/droidlens/stable/macos/arm64/latest.json"));
    auto* startupCheck = new QCheckBox(QStringLiteral("启动时自动静默检查更新"), &dlg);
    startupCheck->setChecked(AppConfig::instance().checkUpdatesOnStartup());

    form->addRow(QStringLiteral("更新源 URL"), feedEdit);
    form->addRow(QString(), startupCheck);
    root->addLayout(form);

    auto* hint = new QLabel(QStringLiteral("留空时不会发起任何网络请求；支持环境变量 DROIDLENS_UPDATE_FEED_URL 覆盖。"), &dlg);
    hint->setProperty("muted", true);
    hint->setWordWrap(true);
    root->addWidget(hint);

    auto* btns = new QDialogButtonBox(QDialogButtonBox::Save | QDialogButtonBox::Cancel, &dlg);
    connect(btns, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
    connect(btns, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
    root->addWidget(btns);

    if (dlg.exec() == QDialog::Accepted) {
        AppConfig::instance().setUpdateFeedUrl(feedEdit->text().trimmed());
        AppConfig::instance().setCheckUpdatesOnStartup(startupCheck->isChecked());
    }
}

} // namespace dl
