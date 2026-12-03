#pragma once

#include "update/UpdateService.h"

#include <QObject>

class QMainWindow;

namespace dl {

class UpdateController : public QObject {
    Q_OBJECT
public:
    explicit UpdateController(QMainWindow* mainWindow);

    void scheduleStartupCheck();
    void checkManually();
    void openSettingsDialog();

private:
    QMainWindow* m_window = nullptr;
    UpdateService* m_service = nullptr;
    bool m_manualCheck = false;
};

} // namespace dl
