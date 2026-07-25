#pragma once

#include <QStringList>
#include <QWidget>

#include "preferences/usersettings.h"

namespace mixxx::tidaldecks {
class Adapter;
}

class QComboBox;
class QLabel;
class QTableWidget;

class WTidalDecks final : public QWidget {
  public:
    explicit WTidalDecks(mixxx::tidaldecks::Adapter* pAdapter,
            UserSettingsPointer pConfig,
            QWidget* pParent = nullptr);

  private:
    void refreshDiagnostics();
    void refreshTools();
    void browseProject();
    void createProject();
    void openProjectInPulsar();
    void addRecentProject(const QString& projectPath);
    void loadRecentProjects();
    void saveRecentProjects() const;
    QString selectedProjectPath() const;
    void runToolCheck(QLabel* pLabel,
            const QString& toolName,
            const QString& executable,
            const QStringList& arguments,
            const QString& requiredLinePrefix = {});
    void showProjectStatus(const QString& message, bool error = false);

    mixxx::tidaldecks::Adapter* const m_pAdapter;
    const UserSettingsPointer m_pConfig;
    QComboBox* const m_pProjectHistory;
    QLabel* const m_pAdapterStatus;
    QLabel* const m_pGhcStatus;
    QLabel* const m_pCabalStatus;
    QLabel* const m_pPulsarStatus;
    QLabel* const m_pPulsarPackageStatus;
    QLabel* const m_pProjectStatus;
    QLabel* const m_pActivitySummary;
    QTableWidget* const m_pRecentCommands;
    QStringList m_recentProjects;
    int m_toolCheckGeneration{0};
};
