#include "controllers/osc/osccontroller.h"

#include <gtest/gtest.h>

#include <QHostAddress>
#include <QSignalSpy>
#include <QUdpSocket>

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

} // namespace
} // namespace mixxx::osc
