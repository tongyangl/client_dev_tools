#include "ui/RuntimeEditPanel.h"

#include "ui/ActionFeedback.h"

#include <QComboBox>
#include <QDoubleSpinBox>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QVBoxLayout>

#include <cmath>

namespace dl {

RuntimeEditPanel::RuntimeEditPanel(QWidget* parent) : QWidget(parent) {
    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(0, 6, 0, 0);
    root->setSpacing(6);

    m_titleLabel = new QLabel(QStringLiteral("运行时修改"), this);
    QFont tf = m_titleLabel->font();
    tf.setPixelSize(11);
    tf.setWeight(QFont::DemiBold);
    m_titleLabel->setFont(tf);
    m_titleLabel->setProperty("muted", true);
    root->addWidget(m_titleLabel);

    m_textSection = new QWidget(this);
    auto* textForm = new QFormLayout(m_textSection);
    textForm->setContentsMargins(0, 0, 0, 0);
    textForm->setSpacing(4);
    m_textEdit = new QLineEdit(m_textSection);
    m_textColorEdit = new QLineEdit(m_textSection);
    m_textColorEdit->setPlaceholderText(QStringLiteral("#RRGGBB 或 #AARRGGBB"));
    m_textSizeSpin = new QDoubleSpinBox(m_textSection);
    m_textSizeSpin->setRange(1.0, 200.0);
    m_textSizeSpin->setDecimals(1);
    m_textSizeLabel = new QLabel(QStringLiteral("字号 (sp)"), m_textSection);

    textForm->addRow(QStringLiteral("文本"), m_textEdit);
    textForm->addRow(QStringLiteral("字色"), m_textColorEdit);
    textForm->addRow(m_textSizeLabel, m_textSizeSpin);
    root->addWidget(m_textSection);

    auto* commonForm = new QFormLayout();
    commonForm->setContentsMargins(0, 0, 0, 0);
    commonForm->setSpacing(4);

    m_bgColorEdit = new QLineEdit(this);
    m_bgColorEdit->setPlaceholderText(QStringLiteral("#RRGGBB 或 #AARRGGBB"));
    m_alphaSpin = new QDoubleSpinBox(this);
    m_alphaSpin->setRange(0.0, 1.0);
    m_alphaSpin->setSingleStep(0.1);
    m_alphaSpin->setDecimals(2);

    m_visibilityCombo = new QComboBox(this);
    m_visibilityCombo->addItem(QStringLiteral("VISIBLE (0)"), 0);
    m_visibilityCombo->addItem(QStringLiteral("INVISIBLE (4)"), 4);
    m_visibilityCombo->addItem(QStringLiteral("GONE (8)"), 8);

    m_paddingRow = new QWidget(this);
    auto* pl = new QHBoxLayout(m_paddingRow);
    pl->setContentsMargins(0, 0, 0, 0);
    m_paddingEdit = new QLineEdit(m_paddingRow);
    m_paddingEdit->setPlaceholderText(QStringLiteral("l,t,r,b"));
    pl->addWidget(m_paddingEdit);

    commonForm->addRow(QStringLiteral("背景色"), m_bgColorEdit);
    commonForm->addRow(QStringLiteral("透明度"), m_alphaSpin);
    commonForm->addRow(QStringLiteral("可见性"), m_visibilityCombo);
    commonForm->addRow(QStringLiteral("内边距"), m_paddingRow);
    root->addLayout(commonForm);

    m_applyBtn = new BusyButton(QStringLiteral("应用运行时修改"), this);
    m_applyBtn->setProperty("role", QStringLiteral("accentSolid"));
    connect(m_applyBtn, &QPushButton::clicked, this, &RuntimeEditPanel::onApplyClicked);
    root->addWidget(m_applyBtn);

    setVisible(false);
}

void RuntimeEditPanel::setTarget(DevicePlatform platform, const QString& sourceEngine, const UiNode* node) {
    m_platform = platform;
    m_sourceEngine = sourceEngine;

    const bool androidEditable = (platform == DevicePlatform::Android &&
                                  sourceEngine == QStringLiteral("CodeLocator") &&
                                  node && !node->memAddr.isEmpty());
    const bool iosEditable = (platform == DevicePlatform::iOS &&
                              sourceEngine == QStringLiteral("Lookin") &&
                              node && (node->lookinViewOid != 0 || node->lookinLayerOid != 0));

    if (!androidEditable && !iosEditable) {
        clear();
        return;
    }

    m_hasTarget = true;
    m_origNode = *node;
    setVisible(true);

    const bool isIos = (platform == DevicePlatform::iOS);
    m_titleLabel->setText(isIos ? QStringLiteral("运行时修改 (Lookin)") : QStringLiteral("运行时修改 (CodeLocator)"));
    m_textSection->setVisible(node->isTextWidget());
    m_textSizeLabel->setText(isIos ? QStringLiteral("字号 (pt)") : QStringLiteral("字号 (sp)"));
    m_paddingRow->setEnabled(!isIos);
    m_paddingEdit->setEnabled(!isIos);

    m_textEdit->setText(node->text);
    m_textColorEdit->setText(node->textColor);
    m_textSizeSpin->setValue(node->textSizeSp > 0.0f ? node->textSizeSp : 14.0);
    m_bgColorEdit->setText(node->backgroundColor);
    m_alphaSpin->setValue(node->alpha);

    if (node->visibilityChar == QLatin1Char('G')) m_visibilityCombo->setCurrentIndex(2);
    else if (node->visibilityChar == QLatin1Char('I')) m_visibilityCombo->setCurrentIndex(1);
    else m_visibilityCombo->setCurrentIndex(0);

    m_paddingEdit->setText(QStringLiteral("%1,%2,%3,%4")
                               .arg(node->padding.left).arg(node->padding.top)
                               .arg(node->padding.right).arg(node->padding.bottom));
}

void RuntimeEditPanel::setSubmitting(bool busy) {
    m_applyBtn->setBusy(busy, QStringLiteral("应用中…"));
}

void RuntimeEditPanel::clear() {
    m_hasTarget = false;
    setVisible(false);
}

void RuntimeEditPanel::onApplyClicked() {
    if (!m_hasTarget) return;

    const int visCode = m_visibilityCombo->currentData().toInt();
    const int origVisCode = (m_origNode.visibilityChar == QLatin1Char('G')) ? 8
                            : (m_origNode.visibilityChar == QLatin1Char('I') ? 4 : 0);

    if (m_platform == DevicePlatform::Android) {
        QVector<RuntimeEditOp> ops;

        if (m_textSection->isVisible()) {
            if (m_textEdit->text() != m_origNode.text) {
                ops.push_back({QStringLiteral("T"), m_textEdit->text()});
            }
            const QString tc = m_textColorEdit->text().trimmed();
            if (!tc.isEmpty() && tc.compare(m_origNode.textColor, Qt::CaseInsensitive) != 0) {
                int32_t argb = 0;
                if (!CodeLocatorParser::parseHexColorToArgbInt(tc, argb)) {
                    emit validationError(QStringLiteral("无效字色格式，请输入 #RRGGBB 或 #AARRGGBB"));
                    return;
                }
                ops.push_back({QStringLiteral("TC"), QString::number(argb)});
            }
            if (m_origNode.textSizeSp > 0.0f && std::abs(m_textSizeSpin->value() - m_origNode.textSizeSp) > 0.05) {
                ops.push_back({QStringLiteral("TS"), QString::number(m_textSizeSpin->value(), 'f', 1)});
            }
        }

        const QString bg = m_bgColorEdit->text().trimmed();
        if (!bg.isEmpty() && bg.compare(m_origNode.backgroundColor, Qt::CaseInsensitive) != 0) {
            int32_t argb = 0;
            if (!CodeLocatorParser::parseHexColorToArgbInt(bg, argb)) {
                emit validationError(QStringLiteral("无效背景色格式，请输入 #RRGGBB 或 #AARRGGBB"));
                return;
            }
            ops.push_back({QStringLiteral("B"), QString::number(argb)});
        }

        if (std::abs(m_alphaSpin->value() - m_origNode.alpha) > 0.005) {
            ops.push_back({QStringLiteral("A"), QString::number(m_alphaSpin->value(), 'f', 2)});
        }
        if (visCode != origVisCode) {
            ops.push_back({QStringLiteral("VF"), QString::number(visCode)});
        }

        const QString origPad = QStringLiteral("%1,%2,%3,%4")
                                    .arg(m_origNode.padding.left).arg(m_origNode.padding.top)
                                    .arg(m_origNode.padding.right).arg(m_origNode.padding.bottom);
        const QString newPad = m_paddingEdit->text().trimmed();
        if (!newPad.isEmpty() && newPad != origPad) {
            const QStringList parts = newPad.split(QLatin1Char(','));
            if (parts.size() != 4) {
                emit validationError(QStringLiteral("内边距格式必须为 l,t,r,b（4 个整数）"));
                return;
            }
            for (const QString& p : parts) {
                bool ok = false;
                p.trimmed().toInt(&ok);
                if (!ok) {
                    emit validationError(QStringLiteral("内边距包含非法整数"));
                    return;
                }
            }
            ops.push_back({QStringLiteral("P"), newPad});
        }

        if (ops.isEmpty()) {
            emit validationError(QStringLiteral("未检测到属性变更"));
            return;
        }
        emit androidEditsSubmitted(m_origNode.memAddr, ops);
        return;
    }

    if (m_platform == DevicePlatform::iOS) {
        const uint64_t oid = m_origNode.lookinViewOid != 0 ? m_origNode.lookinViewOid : m_origNode.lookinLayerOid;
        QVector<LookinAttrEdit> edits;

        if (m_textSection->isVisible()) {
            if (m_textEdit->text() != m_origNode.text) {
                edits.push_back({oid, QStringLiteral("setText:"), m_textEdit->text()});
            }
            const QString tc = m_textColorEdit->text().trimmed();
            if (!tc.isEmpty() && tc.compare(m_origNode.textColor, Qt::CaseInsensitive) != 0) {
                int32_t dummy = 0;
                if (!CodeLocatorParser::parseHexColorToArgbInt(tc, dummy)) {
                    emit validationError(QStringLiteral("无效字色格式"));
                    return;
                }
                edits.push_back({oid, QStringLiteral("setTextColor:"), tc});
            }
            if (m_origNode.textSizeSp > 0.0f && std::abs(m_textSizeSpin->value() - m_origNode.textSizeSp) > 0.05) {
                edits.push_back({oid, QStringLiteral("setLks_fontSize:"), QString::number(m_textSizeSpin->value(), 'f', 1)});
            }
        }

        const QString bg = m_bgColorEdit->text().trimmed();
        if (!bg.isEmpty() && bg.compare(m_origNode.backgroundColor, Qt::CaseInsensitive) != 0) {
            int32_t dummy = 0;
            if (!CodeLocatorParser::parseHexColorToArgbInt(bg, dummy)) {
                emit validationError(QStringLiteral("无效背景色格式"));
                return;
            }
            edits.push_back({oid, QStringLiteral("setLks_backgroundColor:"), bg});
        }

        if (std::abs(m_alphaSpin->value() - m_origNode.alpha) > 0.005) {
            edits.push_back({oid, QStringLiteral("setOpacity:"), QString::number(m_alphaSpin->value(), 'f', 2)});
        }
        if ((visCode != 0) != (origVisCode != 0)) {
            edits.push_back({oid, QStringLiteral("setHidden:"), visCode != 0 ? QStringLiteral("true") : QStringLiteral("false")});
        }

        if (edits.isEmpty()) {
            emit validationError(QStringLiteral("未检测到属性变更"));
            return;
        }
        emit iosEditsSubmitted(edits);
    }
}

} // namespace dl
