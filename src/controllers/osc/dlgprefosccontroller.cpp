#include "controllers/osc/dlgprefosccontroller.h"

#include <QCheckBox>
#include <QFormLayout>
#include <QGroupBox>
#include <QHostAddress>
#include <QLabel>
#include <QLineEdit>
#include <QPlainTextEdit>
#include <QSpinBox>
#include <QTextCursor>
#include <QVBoxLayout>
#include <limits>

#include "controllers/controllermanager.h"
#include "moc_dlgprefosccontroller.cpp"

namespace mixxx::osc {

DlgPrefOscController::DlgPrefOscController(QWidget* pParent,
        UserSettingsPointer pConfig,
        std::shared_ptr<ControllerManager> pControllerManager)
        : DlgPreferencePage(pParent),
          m_pConfig(std::move(pConfig)),
          m_pControllerManager(std::move(pControllerManager)),
          m_pEnabled(new QCheckBox(tr("Enable OSC controller"), this)),
          m_pListenAddress(new QLineEdit(this)),
          m_pListenPort(new QSpinBox(this)),
          m_pFeedbackAddress(new QLineEdit(this)),
          m_pFeedbackPort(new QSpinBox(this)),
          m_pValidation(new QLabel(this)),
          m_pStatus(new QLabel(this)),
          m_pActivityLog(new QPlainTextEdit(this)) {
    auto* pMainLayout = new QVBoxLayout(this);
    auto* pDescription = new QLabel(
            tr("Accept Open Sound Control messages from external controller "
               "applications. OSC is disabled by default and listens on the "
               "loopback interface by default."),
            this);
    pDescription->setWordWrap(true);
    pMainLayout->addWidget(pDescription);
    pMainLayout->addWidget(m_pEnabled);

    auto* pNetworkGroup = new QGroupBox(tr("Network configuration"), this);
    auto* pNetworkLayout = new QFormLayout(pNetworkGroup);
    m_pListenPort->setRange(1, std::numeric_limits<quint16>::max());
    m_pFeedbackPort->setRange(1, std::numeric_limits<quint16>::max());
    pNetworkLayout->addRow(tr("Listen address:"), m_pListenAddress);
    pNetworkLayout->addRow(tr("Listen port:"), m_pListenPort);
    pNetworkLayout->addRow(tr("Feedback address:"), m_pFeedbackAddress);
    pNetworkLayout->addRow(tr("Feedback port:"), m_pFeedbackPort);
    pMainLayout->addWidget(pNetworkGroup);

    m_pValidation->setWordWrap(true);
    pMainLayout->addWidget(m_pValidation);

    auto* pStatusGroup = new QGroupBox(tr("Runtime status"), this);
    auto* pStatusLayout = new QVBoxLayout(pStatusGroup);
    m_pStatus->setTextInteractionFlags(Qt::TextSelectableByMouse);
    m_pStatus->setWordWrap(true);
    pStatusLayout->addWidget(m_pStatus);
    pMainLayout->addWidget(pStatusGroup);

    auto* pActivityGroup = new QGroupBox(tr("OSC activity (last 500 entries)"), this);
    auto* pActivityLayout = new QVBoxLayout(pActivityGroup);
    m_pActivityLog->setReadOnly(true);
    m_pActivityLog->setLineWrapMode(QPlainTextEdit::NoWrap);
    m_pActivityLog->setPlaceholderText(tr("No OSC activity received."));
    pActivityLayout->addWidget(m_pActivityLog);
    pMainLayout->addWidget(pActivityGroup, 1);

    setScrollSafeGuard(m_pListenPort);
    setScrollSafeGuard(m_pFeedbackPort);

    connect(m_pEnabled,
            &QCheckBox::toggled,
            this,
            &DlgPrefOscController::updateEnabledState);
    connect(m_pListenAddress,
            &QLineEdit::textChanged,
            this,
            &DlgPrefOscController::updateValidation);
    connect(m_pFeedbackAddress,
            &QLineEdit::textChanged,
            this,
            &DlgPrefOscController::updateValidation);
    connect(m_pControllerManager.get(),
            &ControllerManager::oscStatusChanged,
            this,
            &DlgPrefOscController::updateRuntimeStatus);
    connect(m_pControllerManager.get(),
            &ControllerManager::oscActivity,
            this,
            &DlgPrefOscController::appendActivity);

    slotUpdate();
}

bool DlgPrefOscController::okayToClose() const {
    QHostAddress address;
    return address.setAddress(m_pListenAddress->text().trimmed()) &&
            address.setAddress(m_pFeedbackAddress->text().trimmed());
}

void DlgPrefOscController::slotUpdate() {
    setConfiguration(loadConfiguration(m_pConfig));
    updateRuntimeStatus(m_pControllerManager->getOscStatus());
    m_pActivityLog->clear();
    const auto activityLog = m_pControllerManager->getOscActivityLog();
    for (const ActivityEntry& entry : activityLog) {
        appendActivity(entry);
    }
}

void DlgPrefOscController::appendActivity(const ActivityEntry& entry) {
    constexpr int kMaxOscActivityEntries = 500;
    const QString direction = entry.direction == ActivityDirection::Inbound
            ? tr("IN")
            : tr("OUT");
    const QString result = entry.accepted ? tr("OK") : tr("REJECTED");
    m_pActivityLog->appendPlainText(tr("%1  %2  %3  %4")
                    .arg(entry.timestamp.toString(
                                 QStringLiteral("HH:mm:ss.zzz")),
                            direction,
                            result,
                            entry.summary));
    while (m_pActivityLog->document()->blockCount() > kMaxOscActivityEntries) {
        QTextCursor cursor(m_pActivityLog->document());
        cursor.select(QTextCursor::BlockUnderCursor);
        cursor.removeSelectedText();
        cursor.deleteChar();
    }
}

void DlgPrefOscController::slotApply() {
    if (!okayToClose()) {
        return;
    }
    const Configuration configuration = configurationFromUi();
    saveConfiguration(m_pConfig, configuration);
    m_pControllerManager->applyOscConfiguration(configuration);
}

void DlgPrefOscController::slotResetToDefaults() {
    setConfiguration(Configuration{});
}

void DlgPrefOscController::updateEnabledState() {
    const bool enabled = m_pEnabled->isChecked();
    m_pListenAddress->setEnabled(enabled);
    m_pListenPort->setEnabled(enabled);
    m_pFeedbackAddress->setEnabled(enabled);
    m_pFeedbackPort->setEnabled(enabled);
}

void DlgPrefOscController::updateValidation() {
    QHostAddress address;
    if (!address.setAddress(m_pListenAddress->text().trimmed())) {
        m_pValidation->setText(tr("The listen address must be a numeric IP address."));
    } else if (!address.setAddress(m_pFeedbackAddress->text().trimmed())) {
        m_pValidation->setText(tr("The feedback address must be a numeric IP address."));
    } else {
        m_pValidation->clear();
    }
}

void DlgPrefOscController::updateRuntimeStatus(const RuntimeStatus& status) {
    switch (status.status) {
    case Status::Disabled:
        m_pStatus->setText(tr("Disabled — %1").arg(status.detail));
        break;
    case Status::Listening:
        m_pStatus->setText(tr("Listening — %1").arg(status.detail));
        break;
    case Status::Error:
        m_pStatus->setText(tr("Error — %1").arg(status.detail));
        break;
    }
}

Configuration DlgPrefOscController::configurationFromUi() const {
    return Configuration{m_pEnabled->isChecked(),
            m_pListenAddress->text().trimmed(),
            static_cast<quint16>(m_pListenPort->value()),
            m_pFeedbackAddress->text().trimmed(),
            static_cast<quint16>(m_pFeedbackPort->value())};
}

void DlgPrefOscController::setConfiguration(const Configuration& configuration) {
    m_pEnabled->setChecked(configuration.enabled);
    m_pListenAddress->setText(configuration.listenAddress);
    m_pListenPort->setValue(configuration.listenPort);
    m_pFeedbackAddress->setText(configuration.feedbackAddress);
    m_pFeedbackPort->setValue(configuration.feedbackPort);
    updateEnabledState();
    updateValidation();
}

} // namespace mixxx::osc
