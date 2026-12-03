#pragma once

#include "update/UpdateService.h"

#include <QDialog>

class QLabel;
class QPlainTextEdit;
class QProgressBar;
class QPushButton;

namespace dl {

class UpdateDialog : public QDialog {
    Q_OBJECT
public:
    explicit UpdateDialog(const UpdateRelease& release, UpdateService* service, QWidget* parent = nullptr);

private:
    void startDownload();
    void onDownloadProgress(qint64 received, qint64 total);
    void onDownloadFinished(const QString& localPath);
    void onDownloadFailed(const QString& reason);

    UpdateRelease m_release;
    UpdateService* m_service = nullptr;
    QString m_downloadedPath;

    QLabel* m_headerLabel = nullptr;
    QLabel* m_statusLabel = nullptr;
    QPlainTextEdit* m_notesEdit = nullptr;
    QProgressBar* m_progressBar = nullptr;
    QPushButton* m_primaryBtn = nullptr;
    QPushButton* m_cancelBtn = nullptr;
};

} // namespace dl
