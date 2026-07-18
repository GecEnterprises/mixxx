#include "controllers/osc/osccontroller.h"

#include <bit>
#include <QElapsedTimer>
#include <QHash>
#include <QHostAddress>
#include <QLoggingCategory>
#include <QNetworkDatagram>
#include <QThread>
#include <QUdpSocket>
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
const QString kTriggerAddress = QStringLiteral("/mixxx/v1/control/trigger");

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

  private slots:
    void readPendingDatagrams() {
        while (m_pSocket && m_pSocket->hasPendingDatagrams()) {
            const DecodeResult result = Codec::decode(m_pSocket->receiveDatagram().data());
            if (!result) {
                warnRateLimited(tr("Dropping invalid OSC packet (decode error %1)")
                                        .arg(static_cast<int>(result.error)));
                continue;
            }
            for (const Message& message : result.messages) {
                dispatch(message);
            }
        }
    }

  private:
    void dispatch(const Message& message) {
        if (message.address == kSetAddress) {
            dispatchSet(message);
        } else if (message.address == kTriggerAddress) {
            dispatchTrigger(message);
        } else {
            qCDebug(kOscControllerLog)
                    << "Dropping unsupported OSC address" << message.address;
        }
    }

    void dispatchSet(const Message& message) {
        if (message.arguments.size() != 3 ||
                !std::holds_alternative<QString>(message.arguments[0]) ||
                !std::holds_alternative<QString>(message.arguments[1]) ||
                !std::holds_alternative<float>(message.arguments[2])) {
            warnRateLimited(tr("Dropping malformed OSC control/set message"));
            return;
        }

        const float value = std::get<float>(message.arguments[2]);
        if (!isFinite(value)) {
            warnRateLimited(tr("Dropping OSC control/set with non-finite value"));
            return;
        }

        if (ControlProxy* pProxy = writeProxy(
                    std::get<QString>(message.arguments[0]),
                    std::get<QString>(message.arguments[1]))) {
            pProxy->set(value);
        }
    }

    void dispatchTrigger(const Message& message) {
        if (message.arguments.size() != 2 ||
                !std::holds_alternative<QString>(message.arguments[0]) ||
                !std::holds_alternative<QString>(message.arguments[1])) {
            warnRateLimited(tr("Dropping malformed OSC control/trigger message"));
            return;
        }

        if (ControlProxy* pProxy = writeProxy(
                    std::get<QString>(message.arguments[0]),
                    std::get<QString>(message.arguments[1]))) {
            pProxy->set(1.0);
            pProxy->set(0.0);
        }
    }

    ControlProxy* writeProxy(const QString& group, const QString& key) {
        const ConfigKey configKey(group, key);
        if (!configKey.isValid()) {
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
            warnRateLimited(tr("Dropping OSC message for unknown control %1, %2")
                                    .arg(group, key));
            return nullptr;
        }
        m_writeProxies.insert(configKey, pProxy);
        return pProxy;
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
