#include "controllers/osc/osccontroller.h"

#include <QElapsedTimer>
#include <QHash>
#include <QHostAddress>
#include <QLoggingCategory>
#include <QNetworkDatagram>
#include <QThread>
#include <QUdpSocket>
#include <bit>
#include <limits>

#include "control/controlproxy.h"
#include "controllers/osc/oscmessage.h"
#include "moc_osccontroller.cpp"

namespace mixxx::osc {
namespace {

const QString kSettingsGroup = QStringLiteral("[OSCController]");
const QString kEnabledKey = QStringLiteral("Enabled");
const QString kListenAddressKey = QStringLiteral("ListenAddress");
const QString kListenPortKey = QStringLiteral("ListenPort");
const QString kFeedbackAddressKey = QStringLiteral("FeedbackAddress");
const QString kFeedbackPortKey = QStringLiteral("FeedbackPort");
const QString kSetAddress = QStringLiteral("/mixxx/v1/control/set");
const QString kSetParameterAddress = QStringLiteral("/mixxx/v1/control/set-parameter");
const QString kTriggerAddress = QStringLiteral("/mixxx/v1/control/trigger");
const QString kTidalDecksApplyAddress =
        QStringLiteral("/mixxx/tidal-decks/v2/deck/apply");

Q_LOGGING_CATEGORY(kOscControllerLog, "controllers.osc")

bool isFinite(float value) {
    constexpr quint32 kExponentMask = 0x7f800000U;
    return (std::bit_cast<quint32>(value) & kExponentMask) != kExponentMask;
}

quint16 readPort(const UserSettingsPointer& pConfig,
        const QString& key,
        quint16 defaultPort) {
    const int port = pConfig->getValue(
            ConfigKey(kSettingsGroup, key), static_cast<int>(defaultPort));
    if (port < 1 || port > std::numeric_limits<quint16>::max()) {
        return defaultPort;
    }
    return static_cast<quint16>(port);
}

} // namespace

class OscController::Worker final : public QObject {
    Q_OBJECT
  public:
    Worker() {
        m_warningTimer.start();
    }

    void applyConfiguration(const Configuration& configuration) {
        stop();
        if (!configuration.enabled) {
            emitStatus(Status::Disabled, tr("OSC is disabled"));
            return;
        }

        QHostAddress listenAddress;
        if (!listenAddress.setAddress(configuration.listenAddress)) {
            emitStatus(Status::Error, tr("Invalid listen address"));
            return;
        }

        m_pSocket = std::make_unique<QUdpSocket>();
        connect(m_pSocket.get(),
                &QUdpSocket::readyRead,
                this,
                &Worker::readPendingDatagrams);
        if (!m_pSocket->bind(listenAddress, configuration.listenPort)) {
            const QString error = m_pSocket->errorString();
            m_pSocket.reset();
            emitStatus(Status::Error, error);
            return;
        }

        emitStatus(Status::Listening,
                tr("Listening on %1:%2")
                        .arg(configuration.listenAddress)
                        .arg(configuration.listenPort));
    }

    void stop() {
        if (m_pSocket) {
            m_pSocket->close();
            m_pSocket.reset();
        }
        qDeleteAll(m_writeProxies);
        m_writeProxies.clear();
    }

  signals:
    void statusChanged(const mixxx::osc::RuntimeStatus& status);
    void activity(const mixxx::osc::ActivityEntry& entry);
    void tidalDecksDeckRequest(const mixxx::tidaldecks::DeckRequest& request);

  private slots:
    void readPendingDatagrams() {
        constexpr int kMaxDatagramsPerTurn = 256;
        int datagramsRead = 0;
        while (m_pSocket && m_pSocket->hasPendingDatagrams() &&
                datagramsRead < kMaxDatagramsPerTurn) {
            ++datagramsRead;
            const DecodeResult result = Codec::decode(m_pSocket->receiveDatagram().data());
            if (!result) {
                emitActivity(false,
                        tr("Invalid packet: decode error %1")
                                .arg(static_cast<int>(result.error)));
                warnRateLimited(tr("Dropping invalid OSC packet (decode error %1)")
                                .arg(static_cast<int>(result.error)));
                continue;
            }
            for (const Message& message : result.messages) {
                dispatch(message);
            }
        }
        if (m_pSocket && m_pSocket->hasPendingDatagrams()) {
            QMetaObject::invokeMethod(
                    this, &Worker::readPendingDatagrams, Qt::QueuedConnection);
        }
    }

  private:
    void dispatch(const Message& message) {
        if (message.address == kSetAddress) {
            dispatchSet(message);
        } else if (message.address == kSetParameterAddress) {
            dispatchSetParameter(message);
        } else if (message.address == kTriggerAddress) {
            dispatchTrigger(message);
        } else if (message.address == kTidalDecksApplyAddress) {
            dispatchTidalDecksApply(message);
        } else {
            emitActivity(false,
                    tr("Unsupported request %1").arg(message.address));
            qCDebug(kOscControllerLog)
                    << "Dropping unsupported OSC address" << message.address;
        }
    }

    void dispatchTidalDecksApply(const Message& message) {
        QString error;
        const auto request =
                mixxx::tidaldecks::DeckRequest::fromOscMessage(message, &error);
        if (!request) {
            emitActivity(false,
                    tr("Malformed %1 request: %2")
                            .arg(message.address, error));
            warnRateLimited(
                    tr("Dropping malformed TidalDecks deck/apply message: %1")
                            .arg(error));
            return;
        }
        emit tidalDecksDeckRequest(*request);
        emitActivity(true,
                tr("%1 request %2, deck %3, Load Code %4")
                        .arg(message.address)
                        .arg(request->requestId)
                        .arg(request->deckNumber)
                        .arg(request->loadCode.value_or(
                                tr("unchanged"))));
    }

    void dispatchSet(const Message& message) {
        if (message.arguments.size() != 3 ||
                !std::holds_alternative<QString>(message.arguments[0]) ||
                !std::holds_alternative<QString>(message.arguments[1]) ||
                !std::holds_alternative<float>(message.arguments[2])) {
            emitActivity(false, tr("Malformed %1 request").arg(kSetAddress));
            warnRateLimited(tr("Dropping malformed OSC control/set message"));
            return;
        }

        const float value = std::get<float>(message.arguments[2]);
        if (!isFinite(value)) {
            emitActivity(false,
                    tr("Rejected %1: non-finite value").arg(kSetAddress));
            warnRateLimited(tr("Dropping OSC control/set with non-finite value"));
            return;
        }

        if (ControlProxy* pProxy = writeProxy(
                    std::get<QString>(message.arguments[0]),
                    std::get<QString>(message.arguments[1]))) {
            pProxy->set(value);
            emitActivity(true,
                    tr("%1 %2, %3 = %4")
                            .arg(kSetAddress,
                                    std::get<QString>(message.arguments[0]),
                                    std::get<QString>(message.arguments[1]),
                                    QString::number(value)));
        }
    }

    void dispatchSetParameter(const Message& message) {
        if (message.arguments.size() != 3 ||
                !std::holds_alternative<QString>(message.arguments[0]) ||
                !std::holds_alternative<QString>(message.arguments[1]) ||
                !std::holds_alternative<float>(message.arguments[2])) {
            emitActivity(false, tr("Malformed %1 request").arg(kSetParameterAddress));
            warnRateLimited(tr("Dropping malformed OSC control/set-parameter message"));
            return;
        }

        const float parameter = std::get<float>(message.arguments[2]);
        if (!isFinite(parameter) || parameter < 0.0F || parameter > 1.0F) {
            emitActivity(false,
                    tr("Rejected %1: parameter must be finite and between 0 and 1")
                            .arg(kSetParameterAddress));
            warnRateLimited(tr("Dropping OSC control/set-parameter outside 0..1"));
            return;
        }

        if (ControlProxy* pProxy = writeProxy(
                    std::get<QString>(message.arguments[0]),
                    std::get<QString>(message.arguments[1]))) {
            pProxy->setParameter(parameter);
            emitActivity(true,
                    tr("%1 %2, %3 = %4")
                            .arg(kSetParameterAddress,
                                    std::get<QString>(message.arguments[0]),
                                    std::get<QString>(message.arguments[1]),
                                    QString::number(parameter)));
        }
    }

    void dispatchTrigger(const Message& message) {
        if (message.arguments.size() != 2 ||
                !std::holds_alternative<QString>(message.arguments[0]) ||
                !std::holds_alternative<QString>(message.arguments[1])) {
            emitActivity(false, tr("Malformed %1 request").arg(kTriggerAddress));
            warnRateLimited(tr("Dropping malformed OSC control/trigger message"));
            return;
        }

        if (ControlProxy* pProxy = writeProxy(
                    std::get<QString>(message.arguments[0]),
                    std::get<QString>(message.arguments[1]))) {
            pProxy->set(1.0);
            pProxy->set(0.0);
            emitActivity(true,
                    tr("%1 %2, %3")
                            .arg(kTriggerAddress,
                                    std::get<QString>(message.arguments[0]),
                                    std::get<QString>(message.arguments[1])));
        }
    }

    ControlProxy* writeProxy(const QString& group, const QString& key) {
        const ConfigKey configKey(group, key);
        if (!configKey.isValid()) {
            emitActivity(false,
                    tr("Rejected control request: empty group or key"));
            warnRateLimited(tr("Dropping OSC message with an empty control group or key"));
            return nullptr;
        }

        if (ControlProxy* pCached = m_writeProxies.value(configKey)) {
            return pCached;
        }

        auto* pProxy = new ControlProxy(configKey,
                this,
                ControlFlag::AllowInvalidKey | ControlFlag::NoWarnIfMissing);
        if (!pProxy->valid()) {
            delete pProxy;
            emitActivity(false,
                    tr("Rejected control request: unknown control %1, %2")
                            .arg(group, key));
            warnRateLimited(tr("Dropping OSC message for unknown control %1, %2")
                            .arg(group, key));
            return nullptr;
        }
        m_writeProxies.insert(configKey, pProxy);
        return pProxy;
    }

    void emitActivity(bool accepted, const QString& summary) {
        emit activity(ActivityEntry{QDateTime::currentDateTime(),
                ActivityDirection::Inbound,
                accepted,
                summary});
    }

    void warnRateLimited(const QString& message) {
        constexpr qint64 kWarningIntervalMillis = 1000;
        if (m_hasWarned && m_warningTimer.elapsed() < kWarningIntervalMillis) {
            ++m_suppressedWarnings;
            return;
        }
        if (m_suppressedWarnings > 0) {
            qCWarning(kOscControllerLog)
                    << message << "(" << m_suppressedWarnings
                    << "similar warnings suppressed)";
        } else {
            qCWarning(kOscControllerLog) << message;
        }
        m_suppressedWarnings = 0;
        m_hasWarned = true;
        m_warningTimer.restart();
    }

    void emitStatus(Status status, const QString& detail) {
        emit statusChanged(RuntimeStatus{status, detail});
    }

    std::unique_ptr<QUdpSocket> m_pSocket;
    QHash<ConfigKey, ControlProxy*> m_writeProxies;
    QElapsedTimer m_warningTimer;
    int m_suppressedWarnings{0};
    bool m_hasWarned{false};
};

Configuration loadConfiguration(const UserSettingsPointer& pConfig) {
    Configuration configuration;
    configuration.enabled =
            pConfig->getValue(ConfigKey(kSettingsGroup, kEnabledKey), false);
    configuration.listenAddress = pConfig->getValue(
            ConfigKey(kSettingsGroup, kListenAddressKey), configuration.listenAddress);
    configuration.listenPort = readPort(pConfig, kListenPortKey, configuration.listenPort);
    configuration.feedbackAddress = pConfig->getValue(
            ConfigKey(kSettingsGroup, kFeedbackAddressKey), configuration.feedbackAddress);
    configuration.feedbackPort =
            readPort(pConfig, kFeedbackPortKey, configuration.feedbackPort);
    return configuration;
}

void saveConfiguration(
        const UserSettingsPointer& pConfig, const Configuration& configuration) {
    pConfig->setValue(ConfigKey(kSettingsGroup, kEnabledKey), configuration.enabled);
    pConfig->setValue(
            ConfigKey(kSettingsGroup, kListenAddressKey), configuration.listenAddress);
    pConfig->setValue(
            ConfigKey(kSettingsGroup, kListenPortKey),
            static_cast<int>(configuration.listenPort));
    pConfig->setValue(
            ConfigKey(kSettingsGroup, kFeedbackAddressKey), configuration.feedbackAddress);
    pConfig->setValue(
            ConfigKey(kSettingsGroup, kFeedbackPortKey),
            static_cast<int>(configuration.feedbackPort));
}

OscController::OscController(QObject* pParent)
        : QObject(pParent),
          m_pThread(std::make_unique<QThread>()),
          m_pWorker(new Worker()) {
    m_pThread->setObjectName(QStringLiteral("OscController"));
    connect(m_pWorker,
            &Worker::statusChanged,
            this,
            &OscController::statusChanged,
            Qt::QueuedConnection);
    connect(m_pWorker,
            &Worker::tidalDecksDeckRequest,
            this,
            &OscController::tidalDecksDeckRequest,
            Qt::QueuedConnection);
    connect(m_pWorker,
            &Worker::activity,
            this,
            &OscController::activity,
            Qt::QueuedConnection);
    m_pWorker->moveToThread(m_pThread.get());
    m_pThread->start(QThread::NormalPriority);
}

OscController::~OscController() {
    QThread* const pOwnerThread = thread();
    QMetaObject::invokeMethod(
            m_pWorker,
            [this, pOwnerThread]() {
                m_pWorker->stop();
                m_pWorker->moveToThread(pOwnerThread);
            },
            Qt::BlockingQueuedConnection);
    m_pThread->quit();
    m_pThread->wait();
    delete m_pWorker;
}

void OscController::applyConfiguration(const Configuration& configuration) {
    QMetaObject::invokeMethod(
            m_pWorker,
            [pWorker = m_pWorker, configuration]() {
                pWorker->applyConfiguration(configuration);
            },
            Qt::QueuedConnection);
}

} // namespace mixxx::osc

#include "osccontroller.moc"
