#include "widget/wtidaldecks.h"

#include <algorithm>
#include <utility>

#include <QComboBox>
#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QFont>
#include <QGroupBox>
#include <QHeaderView>
#include <QHBoxLayout>
#include <QInputDialog>
#include <QJsonArray>
#include <QJsonDocument>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QProcess>
#include <QPushButton>
#include <QSaveFile>
#include <QStandardPaths>
#include <QStyle>
#include <QTableWidget>
#include <QVBoxLayout>

#include "controllers/tidaldecks/tidaldeckadapter.h"

namespace {

const ConfigKey kProjectHistoryKey("[TidalDecks]", "ProjectHistory");
constexpr int kMaxRecentProjects = 10;
const QString kTidalDecksRevision =
        QStringLiteral("0d5c310c0d78e564657e5f5ed360d87e08232641");

QString normalizedPath(const QString& path) {
    const QString trimmed = path.trimmed();
    if (trimmed.isEmpty()) {
        return {};
    }
    const QFileInfo info(QDir::fromNativeSeparators(trimmed));
    const QString canonical = info.canonicalFilePath();
    return QDir::cleanPath(canonical.isEmpty() ? info.absoluteFilePath() : canonical);
}

bool writeProjectFile(
        const QString& path, const QByteArray& contents, QString* pError) {
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly)) {
        *pError = file.errorString();
        return false;
    }
    if (file.write(contents) != contents.size()) {
        *pError = file.errorString();
        file.cancelWriting();
        return false;
    }
    if (!file.commit()) {
        *pError = file.errorString();
        return false;
    }
    return true;
}

QTableWidgetItem* makeTableItem(const QString& text) {
    auto* pItem = new QTableWidgetItem(text);
    pItem->setFlags(pItem->flags() & ~Qt::ItemIsEditable);
    pItem->setTextAlignment(Qt::AlignLeft | Qt::AlignVCenter);
    return pItem;
}

} // namespace

WTidalDecks::WTidalDecks(mixxx::tidaldecks::Adapter* pAdapter,
        UserSettingsPointer pConfig,
        QWidget* pParent)
        : QWidget(pParent),
          m_pAdapter(pAdapter),
          m_pConfig(std::move(pConfig)),
          m_pProjectHistory(new QComboBox(this)),
          m_pAdapterStatus(new QLabel(this)),
          m_pGhcStatus(new QLabel(this)),
          m_pCabalStatus(new QLabel(this)),
          m_pPulsarStatus(new QLabel(this)),
          m_pPulsarPackageStatus(new QLabel(this)),
          m_pProjectStatus(new QLabel(this)),
          m_pActivitySummary(new QLabel(this)),
          m_pRecentCommands(new QTableWidget(this)) {
    auto* pLayout = new QVBoxLayout(this);
    pLayout->setContentsMargins(8, 8, 8, 8);
    pLayout->setSpacing(8);

    auto* pHeaderLayout = new QHBoxLayout();
    auto* pTitleLayout = new QVBoxLayout();
    pTitleLayout->setSpacing(1);
    auto* pTitle = new QLabel(tr("TidalDecks"), this);
    QFont titleFont = pTitle->font();
    titleFont.setBold(true);
    titleFont.setPointSizeF(titleFont.pointSizeF() + 2);
    pTitle->setFont(titleFont);
    auto* pSubtitle = new QLabel(tr("Live-coding workspace"), this);
    pSubtitle->setEnabled(false);
    pTitleLayout->addWidget(pTitle);
    pTitleLayout->addWidget(pSubtitle);
    pHeaderLayout->addLayout(pTitleLayout);
    pHeaderLayout->addStretch();
    m_pAdapterStatus->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
    pHeaderLayout->addWidget(m_pAdapterStatus);
    pLayout->addLayout(pHeaderLayout);

    auto* pTools = new QGroupBox(tr("Tools"), this);
    auto* pToolsLayout = new QFormLayout(pTools);
    pToolsLayout->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
    pToolsLayout->addRow(tr("GHC"), m_pGhcStatus);
    pToolsLayout->addRow(tr("Cabal"), m_pCabalStatus);
    pToolsLayout->addRow(tr("Pulsar"), m_pPulsarStatus);
    pToolsLayout->addRow(tr("Pulsar package"), m_pPulsarPackageStatus);
    auto* pRefreshTools = new QPushButton(tr("Refresh tools"), pTools);
    pRefreshTools->setIcon(style()->standardIcon(QStyle::SP_BrowserReload));
    pToolsLayout->addRow(QString(), pRefreshTools);
    pLayout->addWidget(pTools);

    auto* pProjects = new QGroupBox(tr("Projects"), this);
    auto* pProjectsLayout = new QVBoxLayout(pProjects);
    m_pProjectHistory->setEditable(true);
    m_pProjectHistory->setInsertPolicy(QComboBox::NoInsert);
    m_pProjectHistory->lineEdit()->setPlaceholderText(tr("Choose or enter a project folder"));
    pProjectsLayout->addWidget(m_pProjectHistory);
    auto* pProjectButtons = new QHBoxLayout();
    auto* pCreateProject = new QPushButton(tr("Create project"), pProjects);
    auto* pBrowseProject = new QPushButton(tr("Browse…"), pProjects);
    auto* pOpenPulsar = new QPushButton(tr("Open in Pulsar"), pProjects);
    pCreateProject->setIcon(style()->standardIcon(QStyle::SP_FileDialogNewFolder));
    pBrowseProject->setIcon(style()->standardIcon(QStyle::SP_DirOpenIcon));
    pOpenPulsar->setIcon(style()->standardIcon(QStyle::SP_DialogOpenButton));
    pProjectButtons->addWidget(pCreateProject);
    pProjectButtons->addWidget(pBrowseProject);
    pProjectButtons->addWidget(pOpenPulsar);
    pProjectsLayout->addLayout(pProjectButtons);
    m_pProjectStatus->setWordWrap(true);
    m_pProjectStatus->setVisible(false);
    pProjectsLayout->addWidget(m_pProjectStatus);
    pLayout->addWidget(pProjects);

    auto* pActivity = new QGroupBox(tr("Recent commands"), this);
    auto* pActivityLayout = new QVBoxLayout(pActivity);
    m_pActivitySummary->setEnabled(false);
    pActivityLayout->addWidget(m_pActivitySummary);
    m_pRecentCommands->setColumnCount(4);
    m_pRecentCommands->setHorizontalHeaderLabels(
            {tr("Time"), tr("Deck"), tr("Result"), tr("Command")});
    m_pRecentCommands->setAlternatingRowColors(true);
    m_pRecentCommands->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_pRecentCommands->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_pRecentCommands->setSelectionMode(QAbstractItemView::SingleSelection);
    m_pRecentCommands->setShowGrid(false);
    m_pRecentCommands->setSortingEnabled(true);
    m_pRecentCommands->setWordWrap(false);
    m_pRecentCommands->verticalHeader()->setVisible(false);
    m_pRecentCommands->verticalHeader()->setDefaultSectionSize(24);
    auto* pCommandsHeader = m_pRecentCommands->horizontalHeader();
    pCommandsHeader->setHighlightSections(false);
    pCommandsHeader->setSectionResizeMode(0, QHeaderView::ResizeToContents);
    pCommandsHeader->setSectionResizeMode(1, QHeaderView::ResizeToContents);
    pCommandsHeader->setSectionResizeMode(2, QHeaderView::ResizeToContents);
    pCommandsHeader->setSectionResizeMode(3, QHeaderView::Stretch);
    m_pRecentCommands->sortItems(0, Qt::DescendingOrder);
    pActivityLayout->addWidget(m_pRecentCommands);
    pLayout->addWidget(pActivity, 1);

    if (m_pAdapter) {
        connect(m_pAdapter, &mixxx::tidaldecks::Adapter::diagnosticsChanged,
                this, &WTidalDecks::refreshDiagnostics);
    }
    connect(pRefreshTools, &QPushButton::clicked, this, &WTidalDecks::refreshTools);
    connect(pCreateProject, &QPushButton::clicked, this, &WTidalDecks::createProject);
    connect(pBrowseProject, &QPushButton::clicked, this, &WTidalDecks::browseProject);
    connect(pOpenPulsar, &QPushButton::clicked, this, &WTidalDecks::openProjectInPulsar);

    loadRecentProjects();
    refreshTools();
    refreshDiagnostics();
}

void WTidalDecks::refreshDiagnostics() {
    m_pRecentCommands->setSortingEnabled(false);
    m_pRecentCommands->setRowCount(0);

    if (!m_pAdapter) {
        m_pAdapterStatus->setText(tr("Adapter unavailable"));
        m_pActivitySummary->setText(tr("No adapter activity is available."));
        m_pRecentCommands->setSortingEnabled(true);
        return;
    }

    m_pAdapterStatus->setText(tr("Adapter ready · Runtime unavailable"));
    const auto events = m_pAdapter->recentEvents();
    if (events.isEmpty()) {
        m_pActivitySummary->setText(tr("Waiting for the first TidalDecks command."));
    } else {
        m_pActivitySummary->setText(tr("%n command(s) in the current history", "", events.size()));
        m_pRecentCommands->setRowCount(events.size());
        int row = 0;
        for (auto it = events.crbegin(); it != events.crend(); ++it) {
            const QString deck = it->deckNumber > 0
                    ? tr("Deck %1").arg(it->deckNumber)
                    : tr("System");
            const QString outcome = it->accepted ? tr("Accepted") : tr("Rejected");
            auto* pTime = makeTableItem(
                    it->timestamp.toLocalTime().toString(QStringLiteral("MM-dd HH:mm:ss")));
            pTime->setToolTip(it->timestamp.toLocalTime().toString(Qt::ISODateWithMs));
            auto* pDeck = makeTableItem(deck);
            auto* pOutcome = makeTableItem(outcome);
            pOutcome->setIcon(style()->standardIcon(it->accepted
                            ? QStyle::SP_DialogApplyButton
                            : QStyle::SP_MessageBoxCritical));
            auto* pSummary = makeTableItem(it->summary);
            pSummary->setToolTip(it->summary);
            m_pRecentCommands->setItem(row, 0, pTime);
            m_pRecentCommands->setItem(row, 1, pDeck);
            m_pRecentCommands->setItem(row, 2, pOutcome);
            m_pRecentCommands->setItem(row, 3, pSummary);
            ++row;
        }
    }
    m_pRecentCommands->setSortingEnabled(true);
    m_pRecentCommands->sortItems(0, Qt::DescendingOrder);
}

void WTidalDecks::refreshTools() {
    ++m_toolCheckGeneration;

    const QString ghc = QStandardPaths::findExecutable(QStringLiteral("ghc"));
    const QString cabal = QStandardPaths::findExecutable(QStringLiteral("cabal"));
    const QString pulsar = QStandardPaths::findExecutable(QStringLiteral("pulsar"));

    runToolCheck(m_pGhcStatus, tr("GHC"), ghc, {QStringLiteral("--numeric-version")});
    runToolCheck(m_pCabalStatus, tr("Cabal"), cabal, {QStringLiteral("--numeric-version")});
    runToolCheck(m_pPulsarStatus, tr("Pulsar"), pulsar, {QStringLiteral("--version")});
    runToolCheck(m_pPulsarPackageStatus,
            tr("TidalDecks Pulsar package"),
            pulsar,
            {QStringLiteral("-p"), QStringLiteral("list"), QStringLiteral("--bare")},
            QStringLiteral("tidaldecks@"));
}

void WTidalDecks::runToolCheck(QLabel* pLabel,
        const QString& toolName,
        const QString& executable,
        const QStringList& arguments,
        const QString& requiredLinePrefix) {
    if (executable.isEmpty()) {
        pLabel->setText(tr("Missing"));
        return;
    }

    pLabel->setText(tr("Checking…"));
    const int generation = m_toolCheckGeneration;
    auto* pProcess = new QProcess(this);
    connect(pProcess,
            &QProcess::finished,
            this,
            [this, pProcess, pLabel, toolName, requiredLinePrefix, generation](
                    int exitCode, QProcess::ExitStatus exitStatus) {
                if (generation != m_toolCheckGeneration) {
                    pProcess->deleteLater();
                    return;
                }
                const QString output =
                        QString::fromUtf8(pProcess->readAllStandardOutput() +
                                pProcess->readAllStandardError())
                                .trimmed();
                if (exitStatus != QProcess::NormalExit || exitCode != 0) {
                    pLabel->setText(tr("Unavailable"));
                } else if (!requiredLinePrefix.isEmpty()) {
                    const auto lines = output.split('\n', Qt::SkipEmptyParts);
                    const auto match = std::find_if(
                            lines.cbegin(), lines.cend(), [&requiredLinePrefix](const QString& line) {
                                return line.trimmed().startsWith(requiredLinePrefix);
                            });
                    pLabel->setText(match == lines.cend()
                                    ? tr("Missing")
                                    : tr("Installed — %1").arg(match->trimmed()));
                } else {
                    const QString version = output.section('\n', 0, 0).trimmed();
                    pLabel->setText(version.isEmpty()
                                    ? tr("Installed")
                                    : tr("Installed — %1").arg(version));
                }
                pLabel->setToolTip(tr("%1 executable: %2").arg(toolName, pProcess->program()));
                pProcess->deleteLater();
            });
    connect(pProcess,
            &QProcess::errorOccurred,
            this,
            [this, pProcess, pLabel, generation](QProcess::ProcessError error) {
                if (error == QProcess::FailedToStart) {
                    if (generation == m_toolCheckGeneration) {
                        pLabel->setText(tr("Unavailable"));
                    }
                    pProcess->deleteLater();
                }
            });
    pProcess->start(executable, arguments);
}

void WTidalDecks::loadRecentProjects() {
    if (!m_pConfig) {
        return;
    }
    const QByteArray stored =
            m_pConfig->getValue<QString>(kProjectHistoryKey).toUtf8();
    const QJsonDocument document = QJsonDocument::fromJson(stored);
    if (!document.isArray()) {
        return;
    }
    for (const auto& value : document.array()) {
        const QString path = value.toString();
        if (!path.isEmpty() && !m_recentProjects.contains(path)) {
            m_recentProjects.append(path);
        }
    }
    if (m_recentProjects.size() > kMaxRecentProjects) {
        m_recentProjects = m_recentProjects.mid(0, kMaxRecentProjects);
    }
    m_pProjectHistory->addItems(m_recentProjects);
}

void WTidalDecks::saveRecentProjects() const {
    if (!m_pConfig) {
        return;
    }
    QJsonArray projects;
    for (const auto& path : m_recentProjects) {
        projects.append(path);
    }
    m_pConfig->setValue(kProjectHistoryKey,
            QString::fromUtf8(QJsonDocument(projects).toJson(QJsonDocument::Compact)));
}

QString WTidalDecks::selectedProjectPath() const {
    return normalizedPath(m_pProjectHistory->currentText());
}

void WTidalDecks::addRecentProject(const QString& projectPath) {
    const QString path = normalizedPath(projectPath);
    if (path.isEmpty()) {
        return;
    }
    m_recentProjects.removeAll(path);
    m_recentProjects.prepend(path);
    while (m_recentProjects.size() > kMaxRecentProjects) {
        m_recentProjects.removeLast();
    }
    m_pProjectHistory->clear();
    m_pProjectHistory->addItems(m_recentProjects);
    m_pProjectHistory->setCurrentText(path);
    saveRecentProjects();
}

void WTidalDecks::browseProject() {
    const QString current = selectedProjectPath();
    const QString startPath = QDir(current).exists() ? current : QDir::homePath();
    const QString path = QFileDialog::getExistingDirectory(
            this, tr("Choose TidalDecks project"), startPath);
    if (path.isEmpty()) {
        return;
    }
    addRecentProject(path);
    showProjectStatus(tr("Selected %1").arg(QDir::toNativeSeparators(path)));
}

void WTidalDecks::createProject() {
    const QString parentPath = QFileDialog::getExistingDirectory(
            this, tr("Choose where to create the project"), QDir::homePath());
    if (parentPath.isEmpty()) {
        return;
    }

    bool accepted = false;
    const QString name = QInputDialog::getText(this,
                                 tr("Create TidalDecks project"),
                                 tr("Project folder name:"),
                                 QLineEdit::Normal,
                                 tr("My TidalDecks Set"),
                                 &accepted)
                                 .trimmed();
    if (!accepted || name.isEmpty()) {
        return;
    }
    if (name == QStringLiteral(".") || name == QStringLiteral("..") ||
            name.contains('/') || name.contains('\\')) {
        QMessageBox::warning(this,
                tr("Invalid project name"),
                tr("Use a folder name without slashes."));
        return;
    }

    QDir parent(parentPath);
    const QString projectPath = parent.absoluteFilePath(name);
    QDir project(projectPath);
    if (project.exists() &&
            !project.entryList(QDir::AllEntries | QDir::NoDotAndDotDot).isEmpty()) {
        QMessageBox::warning(this,
                tr("Project folder is not empty"),
                tr("Choose a new name or an empty folder. Existing files were not changed."));
        return;
    }
    if (!QDir().mkpath(QDir(projectPath).filePath(QStringLiteral("src")))) {
        QMessageBox::warning(this,
                tr("Could not create project"),
                tr("Mixxx could not create %1.").arg(QDir::toNativeSeparators(projectPath)));
        return;
    }

    const QByteArray cabalProject =
            QByteArrayLiteral("packages: .\n\n"
                              "source-repository-package\n"
                              "  type: git\n"
                              "  location: https://github.com/GecEnterprises/tidaldecks-lib.git\n"
                              "  tag: ") +
            kTidalDecksRevision.toUtf8() + QByteArrayLiteral("\n");
    const QByteArray cabalFile =
            QByteArrayLiteral("cabal-version: 3.0\n"
                              "name: tidaldecks-session\n"
                              "version: 0.1.0.0\n"
                              "synopsis: Local TidalDecks live-coding session\n"
                              "license: MIT\n"
                              "build-type: Simple\n\n"
                              "library\n"
                              "  exposed-modules: Session\n"
                              "  hs-source-dirs: src\n"
                              "  build-depends:\n"
                              "    base >=4.20 && <4.21,\n"
                              "    tidal-decks ==0.1.0.0\n"
                              "  default-language: GHC2021\n");
    const QByteArray sessionModule =
            QByteArrayLiteral("module Session where\n\n"
                              "import Sound.TidalDecks\n");
    const QByteArray liveExample =
            QByteArrayLiteral("-- TidalDecks live session\n"
                              "-- Replace the Load Codes, then press Shift+Enter on a line.\n\n"
                              "d1 $ setsong \"xxxxxx\" $ pause # volume 0.8\n\n"
                              "d2 $ setsong \"yyyyyy\" $ pause # volume 0.8\n\n"
                              "mixer $ crossfader 0\n");
    const QByteArray readme =
            QByteArrayLiteral("# TidalDecks session\n\n"
                              "Open `live.tidaldecks` in Pulsar. The TidalDecks package starts\n"
                              "a Cabal REPL when you evaluate a line or block.\n");

    const QList<QPair<QString, QByteArray>> files{
            {QStringLiteral("cabal.project"), cabalProject},
            {QStringLiteral("tidaldecks-session.cabal"), cabalFile},
            {QStringLiteral("src/Session.hs"), sessionModule},
            {QStringLiteral("live.tidaldecks"), liveExample},
            {QStringLiteral("README.md"), readme},
    };
    for (const auto& [relativePath, contents] : files) {
        QString error;
        if (!writeProjectFile(project.filePath(relativePath), contents, &error)) {
            QMessageBox::warning(this,
                    tr("Could not create project"),
                    tr("Failed to write %1: %2")
                            .arg(QDir::toNativeSeparators(relativePath), error));
            return;
        }
    }

    addRecentProject(projectPath);
    showProjectStatus(tr("Created %1").arg(QDir::toNativeSeparators(projectPath)));
    openProjectInPulsar();
}

void WTidalDecks::openProjectInPulsar() {
    const QString projectPath = selectedProjectPath();
    if (!QDir(projectPath).exists()) {
        showProjectStatus(tr("Choose an existing project folder first."), true);
        return;
    }
    const QString pulsar = QStandardPaths::findExecutable(QStringLiteral("pulsar"));
    if (pulsar.isEmpty()) {
        showProjectStatus(tr("Pulsar is not installed or is not on PATH."), true);
        return;
    }

    const QString liveFile = QDir(projectPath).filePath(QStringLiteral("live.tidaldecks"));
    QStringList arguments{projectPath};
    if (QFileInfo::exists(liveFile)) {
        arguments.append(liveFile);
    }
    if (!QProcess::startDetached(pulsar, arguments, projectPath)) {
        showProjectStatus(tr("Pulsar could not be started."), true);
        return;
    }
    addRecentProject(projectPath);
    showProjectStatus(tr("Opened %1 in Pulsar.").arg(QDir::toNativeSeparators(projectPath)));
}

void WTidalDecks::showProjectStatus(const QString& message, bool error) {
    m_pProjectStatus->setText(error ? tr("Error: %1").arg(message) : message);
    m_pProjectStatus->setVisible(true);
}
