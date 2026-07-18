#include "controllers/osc/osccontroller.h"

#include <QHostAddress>
#include <QNetworkDatagram>
#include <QThread>
#include <QUdpSocket>
#include <limits>

#include "moc_osccontroller.cpp"

namespace mixxx::osc {
namespace {

const QString kSettingsGroup = QStringLiteral("[OSCController]");
const QString kEnabledKey = QStringLiteral("Enabled");
const QString kListenAddressKey = QStringLiteral("ListenAddress");
const QString kListenPortKey = QStringLiteral("ListenPort");
const QString kFeedbackAddressKey = QStringLiteral("FeedbackAddress");
const QString kFeedbackPortKey = QStringLiteral("FeedbackPort");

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
    Worker() = default;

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
                &Worker::discardPendingDatagrams);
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
    }

  signals:
    void statusChanged(const mixxx::osc::RuntimeStatus& status);

  private slots:
    void discardPendingDatagrams() {
        while (m_pSocket && m_pSocket->hasPendingDatagrams()) {
            m_pSocket->receiveDatagram();
        }
    }

  private:
    void emitStatus(Status status, const QString& detail) {
        emit statusChanged(RuntimeStatus{status, detail});
    }

    std::unique_ptr<QUdpSocket> m_pSocket;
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
