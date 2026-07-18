#pragma once

#include <memory>

#include "controllers/osc/osccontroller.h"
#include "preferences/dialog/dlgpreferencepage.h"

class ControllerManager;
class QCheckBox;
class QLabel;
class QLineEdit;
class QPlainTextEdit;
class QSpinBox;

namespace mixxx::osc {

class DlgPrefOscController final : public DlgPreferencePage {
    Q_OBJECT
  public:
    DlgPrefOscController(QWidget* pParent,
            UserSettingsPointer pConfig,
            std::shared_ptr<ControllerManager> pControllerManager);

    bool okayToClose() const override;

  public slots:
    void slotUpdate() override;
    void slotApply() override;
    void slotResetToDefaults() override;

  private slots:
    void updateEnabledState();
    void updateValidation();
    void updateRuntimeStatus(const mixxx::osc::RuntimeStatus& status);
    void appendActivity(const mixxx::osc::ActivityEntry& entry);

  private:
    Configuration configurationFromUi() const;
    void setConfiguration(const Configuration& configuration);

    UserSettingsPointer m_pConfig;
    std::shared_ptr<ControllerManager> m_pControllerManager;
    QCheckBox* m_pEnabled;
    QLineEdit* m_pListenAddress;
    QSpinBox* m_pListenPort;
    QLineEdit* m_pFeedbackAddress;
    QSpinBox* m_pFeedbackPort;
    QLabel* m_pValidation;
    QLabel* m_pStatus;
    QPlainTextEdit* m_pActivityLog;
};

} // namespace mixxx::osc
