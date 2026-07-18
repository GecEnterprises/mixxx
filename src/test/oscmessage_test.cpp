#include "controllers/osc/oscmessage.h"

#include <gtest/gtest.h>

#include <QtEndian>
#include <bit>
#include <limits>

namespace mixxx::osc {
namespace {

Message controlSetMessage() {
    return Message{QStringLiteral("/mixxx/v1/control/set"),
            {QStringLiteral("[Channel1]"), QStringLiteral("volume"), 0.75F}};
}

TEST(OscMessageTest, DecodeMessage) {
    const QByteArray packet = QByteArray::fromHex(
            "2f6d697878782f76312f636f6e74726f6c2f676574000000"
            "2c69737300000000"
            "0000002a"
            "5b4368616e6e656c315d0000"
            "766f6c756d650000");

    const DecodeResult result = Codec::decode(packet);

    ASSERT_TRUE(result);
    ASSERT_EQ(result.messages.size(), 1);
    EXPECT_EQ(result.messages.first().address, QStringLiteral("/mixxx/v1/control/get"));
    EXPECT_EQ(result.messages.first().arguments,
            (QList<Argument>{qint32{42},
                    QStringLiteral("[Channel1]"),
                    QStringLiteral("volume")}));
}

TEST(OscMessageTest, EncodeMessageMatchesOscWireFormat) {
    const Message message{QStringLiteral("/mixxx/v1/control/get"),
            {qint32{42}, QStringLiteral("[Channel1]"), QStringLiteral("volume")}};

    EXPECT_EQ(Codec::encodeMessage(message).toHex(),
            QByteArray(
                    "2f6d697878782f76312f636f6e74726f6c2f676574000000"
                    "2c69737300000000"
                    "0000002a"
                    "5b4368616e6e656c315d0000"
                    "766f6c756d650000"));
}

TEST(OscMessageTest, EncodeAndDecodeSupportedArguments) {
    const Message message{QStringLiteral("/test"),
            {qint32{-123}, 1.25F, QStringLiteral("héllo")}};

    const QByteArray packet = Codec::encodeMessage(message);
    const DecodeResult result = Codec::decode(packet);

    ASSERT_FALSE(packet.isEmpty());
    ASSERT_TRUE(result);
    EXPECT_EQ(result.messages, (QList<Message>{message}));
}

TEST(OscMessageTest, EncodeAndDecodeSpecialFloatValues) {
    const Message message{QStringLiteral("/float"),
            {std::numeric_limits<float>::infinity(),
                    -std::numeric_limits<float>::infinity(),
                    std::numeric_limits<float>::quiet_NaN()}};

    const DecodeResult result = Codec::decode(Codec::encodeMessage(message));

    ASSERT_TRUE(result);
    ASSERT_EQ(result.messages.first().arguments.size(), 3);
    EXPECT_EQ(std::bit_cast<quint32>(
                      std::get<float>(result.messages.first().arguments.at(0))),
            0x7F800000U);
    EXPECT_EQ(std::bit_cast<quint32>(
                      std::get<float>(result.messages.first().arguments.at(1))),
            0xFF800000U);
    const quint32 nanBits = std::bit_cast<quint32>(
            std::get<float>(result.messages.first().arguments.at(2)));
    EXPECT_EQ(nanBits & 0x7F800000U, 0x7F800000U);
    EXPECT_NE(nanBits & 0x007FFFFFU, 0U);
}

TEST(OscMessageTest, EncodeAndDecodeImmediateBundleInOrder) {
    const QList<Message> messages{controlSetMessage(),
            Message{QStringLiteral("/mixxx/v1/control/trigger"),
                    {QStringLiteral("[Channel1]"), QStringLiteral("play")}}};

    const DecodeResult result = Codec::decode(Codec::encodeImmediateBundle(messages));

    ASSERT_TRUE(result);
    EXPECT_EQ(result.messages, messages);
}

TEST(OscMessageTest, DecodeNestedImmediateBundle) {
    const QByteArray inner = Codec::encodeImmediateBundle({controlSetMessage()});
    QByteArray outer("#bundle\0", 8);
    outer.append(QByteArray::fromHex("0000000000000001"));
    const qsizetype sizeOffset = outer.size();
    outer.resize(sizeOffset + 4);
    qToBigEndian<quint32>(inner.size(), outer.data() + sizeOffset);
    outer.append(inner);

    const DecodeResult result = Codec::decode(outer);

    ASSERT_TRUE(result);
    EXPECT_EQ(result.messages, (QList<Message>{controlSetMessage()}));
}

TEST(OscMessageTest, RejectFutureBundleTimetag) {
    QByteArray packet = Codec::encodeImmediateBundle({controlSetMessage()});
    qToBigEndian<quint64>(2, packet.data() + 8);

    const DecodeResult result = Codec::decode(packet);

    EXPECT_EQ(result.error, DecodeError::UnsupportedTimetag);
    EXPECT_TRUE(result.messages.isEmpty());
}

TEST(OscMessageTest, RejectMalformedPackets) {
    const QList<QPair<QByteArray, DecodeError>> cases{
            {{}, DecodeError::EmptyPacket},
            {QByteArray("/missing-null"), DecodeError::TruncatedData},
            {QByteArray::fromHex("2f78000069000000"), DecodeError::InvalidTypeTag},
            {QByteArray::fromHex("2f7800002c620000"), DecodeError::UnsupportedTypeTag},
            {QByteArray::fromHex("2f7800012c000000"), DecodeError::InvalidString},
            {QByteArray::fromHex("2f7800002c690000"), DecodeError::TruncatedData},
            {QByteArray::fromHex("2f7800002c00000000000000"), DecodeError::TrailingData},
            {QByteArray("#bundle\0", 8), DecodeError::InvalidBundle},
    };

    for (const auto& [packet, expectedError] : cases) {
        EXPECT_EQ(Codec::decode(packet).error, expectedError)
                << "packet: " << packet.toHex().constData();
    }
}

TEST(OscMessageTest, RejectInvalidUtf8) {
    QByteArray packet = QByteArray::fromHex("2f7800002c730000c3280000");

    EXPECT_EQ(Codec::decode(packet).error, DecodeError::InvalidString);
}

TEST(OscMessageTest, RejectInvalidBundleElementSize) {
    QByteArray packet("#bundle\0", 8);
    packet.append(QByteArray::fromHex("000000000000000100000003000000"));

    EXPECT_EQ(Codec::decode(packet).error, DecodeError::InvalidBundle);
}

TEST(OscMessageTest, RejectExcessiveBundleNesting) {
    QByteArray packet = Codec::encodeMessage(controlSetMessage());
    for (int depth = 0; depth <= Codec::kMaxBundleDepth; ++depth) {
        QByteArray bundle("#bundle\0", 8);
        bundle.append(QByteArray::fromHex("0000000000000001"));
        const qsizetype sizeOffset = bundle.size();
        bundle.resize(sizeOffset + 4);
        qToBigEndian<quint32>(packet.size(), bundle.data() + sizeOffset);
        bundle.append(packet);
        packet = std::move(bundle);
    }

    EXPECT_EQ(Codec::decode(packet).error, DecodeError::BundleNestingTooDeep);
}

TEST(OscMessageTest, RejectTooManyBundleElements) {
    const QByteArray message = Codec::encodeMessage(
            Message{QStringLiteral("/test"), {}});
    QByteArray packet("#bundle\0", 8);
    packet.append(QByteArray::fromHex("0000000000000001"));
    for (int i = 0; i <= Codec::kMaxBundleElements; ++i) {
        const qsizetype sizeOffset = packet.size();
        packet.resize(sizeOffset + 4);
        qToBigEndian<quint32>(message.size(), packet.data() + sizeOffset);
        packet.append(message);
    }

    EXPECT_EQ(Codec::decode(packet).error, DecodeError::TooManyBundleElements);
}

TEST(OscMessageTest, RejectOversizedPacketAndString) {
    EXPECT_EQ(Codec::decode(QByteArray(Codec::kMaxPacketSize + 1, '\0')).error,
            DecodeError::PacketTooLarge);
    EXPECT_TRUE(Codec::encodeMessage(
            Message{QStringLiteral("/test"), {QString(Codec::kMaxStringSize + 1, 'x')}})
                    .isEmpty());
}

TEST(OscMessageTest, RejectInvalidMessagesWhenEncoding) {
    EXPECT_TRUE(Codec::encodeMessage(Message{QStringLiteral("invalid"), {}}).isEmpty());
    EXPECT_TRUE(Codec::encodeMessage(Message{QStringLiteral("/"), {}}).isEmpty());
    EXPECT_TRUE(Codec::encodeMessage(
            Message{QStringLiteral("/test"), {QStringLiteral("contains\0null")}})
                    .isEmpty());
}

} // namespace
} // namespace mixxx::osc
