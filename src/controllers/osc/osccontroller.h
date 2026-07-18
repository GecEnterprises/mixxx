#pragma once

#include <QDateTime>
#include <QObject>
#include <QString>
#include <memory>

#include "preferences/usersettings.h"
#include "controllers/tidaldecks/tidaldeckrequest.h"

class QThread;

namespace mixxx::osc {

struct Configuration {
    bool enabled{false};
    QString listenAddress{QStringLiteral("127.0.0.1")};
    quint16 listenPort{7000};
    QString feedbackAddress{QStringLiteral("127.0.0.1")};
    quint16 feedbackPort{7001};

    bool operator==(const Configuration&) const = default;
};

enum class Status {
    Disabled,
    Listening,
    Error,
};

struct RuntimeStatus {
    Status status{Status::Disabled};
    QString detail;

    bool operator==(const RuntimeStatus&) const = default;
};

enum class ActivityDirection {
    Inbound,
    Outbound,
};

struct ActivityEntry {
    QDateTime timestamp;
    ActivityDirection direction{ActivityDirection::Inbound};
    bool accepted{false};
    QString summary;

    bool operator==(const ActivityEntry&) const = default;
};

Configuration loadConfiguration(const UserSettingsPointer& pConfig);
void saveConfiguration(
        const UserSettingsPointer& pConfig, const Configuration& configuration);

class OscController final : public QObject {
    Q_OBJECT
  public:
    explicit OscController(QObject* pParent = nullptr);
    ~OscController() override;

    void applyConfiguration(const Configuration& configuration);

  signals:
    void statusChanged(const mixxx::osc::RuntimeStatus& status);
    void activity(const mixxx::osc::ActivityEntry& entry);
    void tidalDecksDeckRequest(const mixxx::tidaldecks::DeckRequest& request);

  private:
    class Worker;

    std::unique_ptr<QThread> m_pThread;
    Worker* m_pWorker;
};

} // namespace mixxx::osc

Q_DECLARE_METATYPE(mixxx::osc::Configuration)
Q_DECLARE_METATYPE(mixxx::osc::RuntimeStatus)
Q_DECLARE_METATYPE(mixxx::osc::ActivityEntry)
