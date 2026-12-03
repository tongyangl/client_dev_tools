#pragma once

#include "core/PlatformTypes.h"
#include "inspector/CodeLocatorParser.h"
#include "inspector/UiNode.h"
#include "ios/LookinProtocol.h"

#include <QWidget>

class QComboBox;
class QDoubleSpinBox;
class QLineEdit;
class QLabel;

namespace dl {

class BusyButton;

class RuntimeEditPanel : public QWidget {
    Q_OBJECT
public:
    explicit RuntimeEditPanel(QWidget* parent = nullptr);

    void setTarget(DevicePlatform platform, const QString& sourceEngine, const UiNode* node);
    void setSubmitting(bool busy);
    void clear();

signals:
    void androidEditsSubmitted(const QString& memAddr, const QVector<dl::RuntimeEditOp>& ops);
    void iosEditsSubmitted(const QVector<dl::LookinAttrEdit>& edits);
    void validationError(const QString& message);

private:
    void onApplyClicked();

    DevicePlatform m_platform = DevicePlatform::Android;
    QString m_sourceEngine;
    bool m_hasTarget = false;
    UiNode m_origNode;

    QLabel* m_titleLabel = nullptr;
    QWidget* m_textSection = nullptr;
    QLineEdit* m_textEdit = nullptr;
    QLineEdit* m_textColorEdit = nullptr;
    QDoubleSpinBox* m_textSizeSpin = nullptr;
    QLabel* m_textSizeLabel = nullptr;

    QLineEdit* m_bgColorEdit = nullptr;
    QDoubleSpinBox* m_alphaSpin = nullptr;
    QComboBox* m_visibilityCombo = nullptr;
    QWidget* m_paddingRow = nullptr;
    QLineEdit* m_paddingEdit = nullptr;
    BusyButton* m_applyBtn = nullptr;
};

} // namespace dl
