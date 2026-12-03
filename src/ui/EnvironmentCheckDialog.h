#pragma once

#include "core/EnvironmentChecker.h"

#include <QDialog>

class QLabel;
class QLineEdit;
class QTableWidget;

namespace dl {

class BusyButton;

class EnvironmentCheckDialog : public QDialog {
    Q_OBJECT
public:
    explicit EnvironmentCheckDialog(const EnvironmentReport& initialReport, QWidget* parent = nullptr);

    const EnvironmentReport& latestReport() const { return m_report; }

private:
    void populateReport(const EnvironmentReport& report);
    void recheck();
    void browseTool(QLineEdit* targetEdit, const QString& title);

    EnvironmentReport m_report;
    QTableWidget* m_table = nullptr;
    QLineEdit* m_adbEdit = nullptr;
    QLineEdit* m_scrcpyEdit = nullptr;
    QLineEdit* m_hdcEdit = nullptr;
    QLineEdit* m_devicectlEdit = nullptr;
    QLabel* m_summaryLabel = nullptr;
    BusyButton* m_restartAdbBtn = nullptr;
};

} // namespace dl
