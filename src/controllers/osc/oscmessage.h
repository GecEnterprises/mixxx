#pragma once

#include <QByteArray>
#include <QList>
#include <QString>
#include <variant>

namespace mixxx::osc {

using Argument = std::variant<qint32, float, QString>;

struct Message {
    QString address;
    QList<Argument> arguments;

    bool operator==(const Message&) const = default;
};

enum class DecodeError {
    None,
    EmptyPacket,
    PacketTooLarge,
    InvalidAddress,
    InvalidString,
    InvalidTypeTag,
    UnsupportedTypeTag,
    TruncatedData,
    InvalidBundle,
    UnsupportedTimetag,
    BundleNestingTooDeep,
    TooManyBundleElements,
    TrailingData,
};

struct DecodeResult {
    QList<Message> messages;
    DecodeError error{DecodeError::None};

    explicit operator bool() const {
        return error == DecodeError::None;
    }
};

class Codec final {
  public:
    static constexpr qsizetype kMaxPacketSize = 65507;
    static constexpr qsizetype kMaxStringSize = 1024;
    static constexpr int kMaxBundleDepth = 8;
    static constexpr int kMaxBundleElements = 1024;

    static DecodeResult decode(const QByteArray& packet);
    static QByteArray encodeMessage(const Message& message);
    static QByteArray encodeImmediateBundle(const QList<Message>& messages);
};

} // namespace mixxx::osc
