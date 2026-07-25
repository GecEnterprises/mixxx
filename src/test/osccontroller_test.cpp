#include "controllers/osc/osccontroller.h"

#include <gtest/gtest.h>

#include <QHostAddress>
#include <QSignalSpy>
#include <QTest>
#include <QUdpSocket>
#include <limits>

#include "control/controlobject.h"
#include "control/controlpotmeter.h"
#include "control/controlproxy.h"
#include "controllers/osc/oscmessage.h"
#include "test/mixxxtest.h"

namespace mixxx::osc {
namespace {

RuntimeStatus takeStatus(QSignalSpy* pSpy) {
    EXPECT_FALSE(pSpy->isEmpty());
    return pSpy->takeFirst().first().value<RuntimeStatus>();
}

class OscControllerTest : public MixxxTest {
  protected:
    void SetUp() override {
        qRegisterMetaType<RuntimeStatus>();
        qRegisterMetaType<ActivityEntry>();
        qRegisterMetaType<mixxx::tidaldecks::DeckRequest>();
    }

    Configuration startController(OscController* pController) {
        QUdpSocket portProbe;
        EXPECT_TRUE(portProbe.bind(QHostAddress::LocalHost, 0));
        const quint16 port = portProbe.localPort();
        portProbe.close();

        QSignalSpy statusSpy(pController, &OscController::statusChanged);
        Configuration configuration;
        configuration.enabled = true;
        configuration.listenPort = port;
        pController->applyConfiguration(configuration);
        EXPECT_TRUE(statusSpy.wait());
        if (!statusSpy.isEmpty()) {
            EXPECT_EQ(takeStatus(&statusSpy).status, Status::Listening);
        }
        return configuration;
    }

    void send(const Configuration& configuration, const Message& message) {
        const QByteArray packet = Codec::encodeMessage(message);
        ASSERT_FALSE(packet.isEmpty());
        sendPacket(configuration, packet);
    }

    void sendPacket(const Configuration& configuration, const QByteArray& packet) {
        QUdpSocket sender;
        ASSERT_EQ(sender.writeDatagram(
                          packet, QHostAddress::LocalHost, configuration.listenPort),
                packet.size());
    }
};

TEST_F(OscControllerTest, ConfigurationDefaults) {
    EXPECT_EQ(loadConfiguration(config()), Configuration{});
}

TEST_F(OscControllerTest, ConfigurationRoundTrip) {
    const Configuration expected{
            true, QStringLiteral("127.0.0.2"), 9000, QStringLiteral("127.0.0.3"), 9001};

    saveConfiguration(config(), expected);
    saveAndReloadConfig();

    EXPECT_EQ(loadConfiguration(config()), expected);
}

TEST_F(OscControllerTest, InvalidStoredPortsUseDefaults) {
    config()->setValue(ConfigKey(QStringLiteral("[OSCController]"),
                               QStringLiteral("ListenPort")),
            0);
    config()->setValue(ConfigKey(QStringLiteral("[OSCController]"),
                               QStringLiteral("FeedbackPort")),
            70000);

    EXPECT_EQ(loadConfiguration(config()).listenPort, Configuration{}.listenPort);
    EXPECT_EQ(loadConfiguration(config()).feedbackPort, Configuration{}.feedbackPort);
}

TEST_F(OscControllerTest, DisabledConfigurationReportsDisabled) {
    OscController controller;
    QSignalSpy statusSpy(&controller, &OscController::statusChanged);

    controller.applyConfiguration(Configuration{});

    ASSERT_TRUE(statusSpy.wait());
    EXPECT_EQ(takeStatus(&statusSpy).status, Status::Disabled);
}

TEST_F(OscControllerTest, EnabledConfigurationBindsSocket) {
    QUdpSocket portProbe;
    ASSERT_TRUE(portProbe.bind(QHostAddress::LocalHost, 0));
    const quint16 port = portProbe.localPort();
    portProbe.close();

    OscController controller;
    QSignalSpy statusSpy(&controller, &OscController::statusChanged);
    Configuration configuration;
    configuration.enabled = true;
    configuration.listenPort = port;

    controller.applyConfiguration(configuration);

    ASSERT_TRUE(statusSpy.wait());
    EXPECT_EQ(takeStatus(&statusSpy).status, Status::Listening);
}

TEST_F(OscControllerTest, OccupiedPortReportsError) {
    QUdpSocket blocker;
    ASSERT_TRUE(blocker.bind(QHostAddress::LocalHost, 0));

    OscController controller;
    QSignalSpy statusSpy(&controller, &OscController::statusChanged);
    Configuration configuration;
    configuration.enabled = true;
    configuration.listenPort = blocker.localPort();

    controller.applyConfiguration(configuration);

    ASSERT_TRUE(statusSpy.wait());
    EXPECT_EQ(takeStatus(&statusSpy).status, Status::Error);
}

TEST_F(OscControllerTest, InvalidAddressReportsError) {
    OscController controller;
    QSignalSpy statusSpy(&controller, &OscController::statusChanged);
    Configuration configuration;
    configuration.enabled = true;
    configuration.listenAddress = QStringLiteral("localhost");

    controller.applyConfiguration(configuration);

    ASSERT_TRUE(statusSpy.wait());
    EXPECT_EQ(takeStatus(&statusSpy).status, Status::Error);
}

TEST_F(OscControllerTest, ReconfigurationReleasesPreviousPort) {
    QUdpSocket portProbe;
    ASSERT_TRUE(portProbe.bind(QHostAddress::LocalHost, 0));
    const quint16 port = portProbe.localPort();
    portProbe.close();

    OscController controller;
    QSignalSpy statusSpy(&controller, &OscController::statusChanged);
    Configuration configuration;
    configuration.enabled = true;
    configuration.listenPort = port;
    controller.applyConfiguration(configuration);
    ASSERT_TRUE(statusSpy.wait());
    EXPECT_EQ(takeStatus(&statusSpy).status, Status::Listening);

    controller.applyConfiguration(Configuration{});
    ASSERT_TRUE(statusSpy.wait());
    EXPECT_EQ(takeStatus(&statusSpy).status, Status::Disabled);

    QUdpSocket replacement;
    EXPECT_TRUE(replacement.bind(QHostAddress::LocalHost, port));
}

TEST_F(OscControllerTest, SetWritesExistingControl) {
    const ConfigKey key(QStringLiteral("[OscControllerTest]"), QStringLiteral("value"));
    ControlObject control(key);
    OscController controller;
    const Configuration configuration = startController(&controller);

    send(configuration,
            Message{QStringLiteral("/mixxx/v1/control/set"),
                    {key.group, key.item, 0.625F}});

    QTRY_COMPARE_WITH_TIMEOUT(control.get(), 0.625, 1000);
}

TEST_F(OscControllerTest, SetParameterWritesNormalizedControlValue) {
    const ConfigKey key(
            QStringLiteral("[OscControllerTest]"), QStringLiteral("parameter"));
    ControlPotmeter control(key, -10.0, 10.0);
    OscController controller;
    const Configuration configuration = startController(&controller);

    send(configuration,
            Message{QStringLiteral("/mixxx/v1/control/set-parameter"),
                    {key.group, key.item, 0.75F}});

    QTRY_COMPARE_WITH_TIMEOUT(control.getParameter(), 0.75, 1000);
    EXPECT_EQ(control.get(), 5.0);
}

TEST_F(OscControllerTest, InvalidSetParameterMessagesAreDropped) {
    const ConfigKey key(QStringLiteral("[OscControllerTest]"),
            QStringLiteral("parameter-unchanged"));
    ControlPotmeter control(key, -10.0, 10.0);
    control.setParameter(0.25);
    OscController controller;
    const Configuration configuration = startController(&controller);

    send(configuration,
            Message{QStringLiteral("/mixxx/v1/control/set-parameter"),
                    {key.group, key.item, 1.5F}});
    send(configuration,
            Message{QStringLiteral("/mixxx/v1/control/set-parameter"),
                    {key.group, key.item, qint32{1}}});

    QTest::qWait(100);
    EXPECT_EQ(control.getParameter(), 0.25);
}

TEST_F(OscControllerTest, TriggerPulsesExistingControl) {
    const ConfigKey key(QStringLiteral("[OscControllerTest]"), QStringLiteral("trigger"));
    ControlObject control(key, false);
    ControlProxy observer(key);
    QObject receiver;
    QList<double> values;
    ASSERT_TRUE(observer.connectValueChanged(
            &receiver,
            [&values](double value) {
                values.append(value);
            },
            Qt::QueuedConnection));
    OscController controller;
    const Configuration configuration = startController(&controller);

    send(configuration,
            Message{QStringLiteral("/mixxx/v1/control/trigger"),
                    {key.group, key.item}});

    QTRY_COMPARE_WITH_TIMEOUT(values.size(), 2, 1000);
    EXPECT_EQ(values, (QList<double>{1.0, 0.0}));
    EXPECT_EQ(control.get(), 0.0);
}

TEST_F(OscControllerTest, DispatchesTidalDecksRequest) {
    OscController controller;
    QSignalSpy requestSpy(&controller, &OscController::tidalDecksDeckRequest);
    const Configuration configuration = startController(&controller);

    send(configuration,
            Message{QStringLiteral("/mixxx/tidal-decks/v2/deck/apply"),
                    {qint32{42},
                            qint32{1},
                            QStringLiteral("load"),
                            QStringLiteral("funstu"),
                            QStringLiteral("volume"),
                            0.5F,
                            QStringLiteral("transport"),
                            qint32{1},
                            QStringLiteral("crossfade.assignment"),
                            qint32{2},
                            QStringLiteral("hotcue.goto"),
                            qint32{2}}});

    ASSERT_TRUE(requestSpy.wait());
    const auto request = requestSpy.takeFirst()
                                 .first()
                                 .value<mixxx::tidaldecks::DeckRequest>();
    EXPECT_EQ(request.deckNumber, 1);
    EXPECT_EQ(request.requestId, 42);
    ASSERT_TRUE(request.loadCode);
    EXPECT_EQ(*request.loadCode, QStringLiteral("funstu"));
    ASSERT_TRUE(request.volume);
    EXPECT_FLOAT_EQ(*request.volume, 0.5F);
    ASSERT_TRUE(request.transport);
    EXPECT_EQ(*request.transport, mixxx::tidaldecks::Transport::Play);
    EXPECT_EQ(request.crossfadeAssignment,
            mixxx::tidaldecks::CrossfadeAssignment::Right);
    ASSERT_EQ(request.actions.size(), 1);
    EXPECT_EQ(request.actions[0].type,
            mixxx::tidaldecks::DeckActionType::HotcueGoto);
    EXPECT_EQ(request.actions[0].value, 2);
}

TEST_F(OscControllerTest, InvalidSetMessagesAreDropped) {
    const ConfigKey key(QStringLiteral("[OscControllerTest]"), QStringLiteral("unchanged"));
    ControlObject control(key);
    control.set(0.25);
    OscController controller;
    const Configuration configuration = startController(&controller);

    send(configuration,
            Message{QStringLiteral("/mixxx/v1/control/set"),
                    {key.group, key.item, qint32{1}}});
    send(configuration,
            Message{QStringLiteral("/mixxx/v1/control/set"),
                    {key.group,
                            key.item,
                            std::numeric_limits<float>::quiet_NaN()}});
    send(configuration,
            Message{QStringLiteral("/mixxx/v1/control/set"),
                    {QString{}, key.item, 1.0F}});

    QTest::qWait(100);
    EXPECT_EQ(control.get(), 0.25);
}

TEST_F(OscControllerTest, UnknownControlIsDroppedWithoutCreatingIt) {
    const ConfigKey key(
            QStringLiteral("[OscControllerTest]"), QStringLiteral("does_not_exist"));
    ASSERT_FALSE(ControlObject::exists(key));
    OscController controller;
    const Configuration configuration = startController(&controller);

    send(configuration,
            Message{QStringLiteral("/mixxx/v1/control/set"),
                    {key.group, key.item, 1.0F}});

    QTest::qWait(100);
    EXPECT_FALSE(ControlObject::exists(key));
}

TEST_F(OscControllerTest, ActivityReportsAcceptedAndRejectedRequests) {
    const ConfigKey key(QStringLiteral("[OscControllerTest]"), QStringLiteral("activity"));
    ControlObject control(key);
    OscController controller;
    QSignalSpy activitySpy(&controller, &OscController::activity);
    const Configuration configuration = startController(&controller);

    send(configuration,
            Message{QStringLiteral("/mixxx/v1/control/set"),
                    {key.group, key.item, 0.5F}});
    ASSERT_TRUE(activitySpy.wait());
    const ActivityEntry accepted =
            activitySpy.takeFirst().first().value<ActivityEntry>();
    EXPECT_TRUE(accepted.accepted);
    EXPECT_EQ(accepted.direction, ActivityDirection::Inbound);
    EXPECT_TRUE(accepted.summary.contains(QStringLiteral("control/set")));

    send(configuration,
            Message{QStringLiteral("/mixxx/v1/not-supported"), {}});
    ASSERT_TRUE(activitySpy.wait());
    const ActivityEntry rejected =
            activitySpy.takeFirst().first().value<ActivityEntry>();
    EXPECT_FALSE(rejected.accepted);
    EXPECT_TRUE(rejected.summary.contains(QStringLiteral("not-supported")));
}

TEST_F(OscControllerTest, ImmediateBundleDispatchesMessagesInOrder) {
    const ConfigKey key(QStringLiteral("[OscControllerTest]"), QStringLiteral("bundle"));
    ControlObject control(key);
    OscController controller;
    QSignalSpy activitySpy(&controller, &OscController::activity);
    const Configuration configuration = startController(&controller);
    const QList<Message> messages{
            {QStringLiteral("/mixxx/v1/control/set"),
                    {key.group, key.item, 0.25F}},
            {QStringLiteral("/mixxx/v1/control/set"),
                    {key.group, key.item, 0.75F}},
    };

    sendPacket(configuration, Codec::encodeImmediateBundle(messages));

    QTRY_COMPARE_WITH_TIMEOUT(control.get(), 0.75, 1000);
    QTRY_COMPARE_WITH_TIMEOUT(activitySpy.size(), 2, 1000);
    EXPECT_TRUE(activitySpy.at(0).first().value<ActivityEntry>().accepted);
    EXPECT_TRUE(activitySpy.at(1).first().value<ActivityEntry>().accepted);
}

TEST_F(OscControllerTest, InvalidPacketDoesNotPreventLaterRequests) {
    const ConfigKey key(QStringLiteral("[OscControllerTest]"), QStringLiteral("recovery"));
    ControlObject control(key);
    OscController controller;
    QSignalSpy activitySpy(&controller, &OscController::activity);
    const Configuration configuration = startController(&controller);

    sendPacket(configuration, QByteArray::fromHex("01020304"));
    ASSERT_TRUE(activitySpy.wait());
    EXPECT_FALSE(activitySpy.takeFirst().first().value<ActivityEntry>().accepted);

    send(configuration,
            Message{QStringLiteral("/mixxx/v1/control/set"),
                    {key.group, key.item, 0.875F}});
    QTRY_COMPARE_WITH_TIMEOUT(control.get(), 0.875, 1000);
}

} // namespace
} // namespace mixxx::osc
