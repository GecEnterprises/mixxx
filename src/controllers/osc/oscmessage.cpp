#include "controllers/osc/oscmessage.h"

#include <QtEndian>
#include <bit>
#include <limits>

namespace mixxx::osc {
namespace {

constexpr quint64 kImmediateTimetag = 1;
constexpr QByteArrayView kBundlePrefix("#bundle\0", 8);

class Decoder final {
  public:
    explicit Decoder(const QByteArray& packet)
            : m_packet(packet) {
    }

    DecodeResult decode() {
        if (m_packet.isEmpty()) {
            return result(DecodeError::EmptyPacket);
        }
        if (m_packet.size() > Codec::kMaxPacketSize) {
            return result(DecodeError::PacketTooLarge);
        }

        const DecodeError error = decodePacket(QByteArrayView(m_packet), 0);
        return result(error);
    }

  private:
    DecodeResult result(DecodeError error) {
        if (error != DecodeError::None) {
            m_messages.clear();
        }
        return DecodeResult{std::move(m_messages), error};
    }

    DecodeError decodePacket(QByteArrayView packet, int depth) {
        if (packet.startsWith(kBundlePrefix)) {
            return decodeBundle(packet, depth);
        }
        return decodeMessage(packet);
    }

    DecodeError decodeBundle(QByteArrayView packet, int depth) {
        if (depth >= Codec::kMaxBundleDepth) {
            return DecodeError::BundleNestingTooDeep;
        }
        if (packet.size() < 16 || !packet.startsWith(kBundlePrefix)) {
            return DecodeError::InvalidBundle;
        }

        const quint64 timetag = qFromBigEndian<quint64>(packet.data() + 8);
        if (timetag != kImmediateTimetag) {
            return DecodeError::UnsupportedTimetag;
        }

        qsizetype offset = 16;
        while (offset < packet.size()) {
            if (++m_bundleElementCount > Codec::kMaxBundleElements) {
                return DecodeError::TooManyBundleElements;
            }
            if (packet.size() - offset < 4) {
                return DecodeError::TruncatedData;
            }

            const quint32 elementSize = qFromBigEndian<quint32>(packet.data() + offset);
            offset += 4;
            if (elementSize == 0 || elementSize % 4 != 0 ||
                    elementSize > static_cast<quint32>(packet.size() - offset)) {
                return DecodeError::InvalidBundle;
            }

            const DecodeError error = decodePacket(packet.sliced(offset, elementSize), depth + 1);
            if (error != DecodeError::None) {
                return error;
            }
            offset += elementSize;
        }
        return offset == packet.size() ? DecodeError::None : DecodeError::TrailingData;
    }

    DecodeError decodeMessage(QByteArrayView packet) {
        qsizetype offset = 0;
        QString address;
        DecodeError error = readString(packet, &offset, &address);
        if (error != DecodeError::None) {
            return error;
        }
        if (!address.startsWith('/') || address.size() < 2) {
            return DecodeError::InvalidAddress;
        }

        QString typeTags;
        error = readString(packet, &offset, &typeTags);
        if (error != DecodeError::None) {
            return error;
        }
        if (!typeTags.startsWith(',')) {
            return DecodeError::InvalidTypeTag;
        }

        Message message{address, {}};
        message.arguments.reserve(typeTags.size() - 1);
        for (const QChar typeTag : typeTags.sliced(1)) {
            switch (typeTag.unicode()) {
            case 'i': {
                if (packet.size() - offset < 4) {
                    return DecodeError::TruncatedData;
                }
                message.arguments.append(qFromBigEndian<qint32>(packet.data() + offset));
                offset += 4;
                break;
            }
            case 'f': {
                if (packet.size() - offset < 4) {
                    return DecodeError::TruncatedData;
                }
                const quint32 bits = qFromBigEndian<quint32>(packet.data() + offset);
                message.arguments.append(std::bit_cast<float>(bits));
                offset += 4;
                break;
            }
            case 's': {
                QString value;
                error = readString(packet, &offset, &value);
                if (error != DecodeError::None) {
                    return error;
                }
                message.arguments.append(std::move(value));
                break;
            }
            default:
                return DecodeError::UnsupportedTypeTag;
            }
        }

        if (offset != packet.size()) {
            return DecodeError::TrailingData;
        }
        m_messages.append(std::move(message));
        return DecodeError::None;
    }

    static DecodeError readString(
            QByteArrayView packet, qsizetype* pOffset, QString* pValue) {
        const qsizetype start = *pOffset;
        const qsizetype terminator = packet.indexOf('\0', start);
        if (terminator < 0) {
            return DecodeError::TruncatedData;
        }
        const qsizetype length = terminator - start;
        if (length > Codec::kMaxStringSize) {
            return DecodeError::InvalidString;
        }

        const QByteArrayView encoded = packet.sliced(start, length);
        const QString decoded = QString::fromUtf8(encoded);
        if (decoded.toUtf8() != encoded) {
            return DecodeError::InvalidString;
        }

        const qsizetype paddedEnd = (terminator + 4) & ~qsizetype(3);
        if (paddedEnd > packet.size()) {
            return DecodeError::TruncatedData;
        }
        for (qsizetype i = terminator; i < paddedEnd; ++i) {
            if (packet.at(i) != '\0') {
                return DecodeError::InvalidString;
            }
        }

        *pOffset = paddedEnd;
        *pValue = decoded;
        return DecodeError::None;
    }

    const QByteArray& m_packet;
    QList<Message> m_messages;
    int m_bundleElementCount{0};
};

bool appendString(QByteArray* pPacket, const QString& value) {
    const QByteArray encoded = value.toUtf8();
    if (encoded.size() > Codec::kMaxStringSize || encoded.contains('\0')) {
        return false;
    }
    pPacket->append(encoded);
    pPacket->append('\0');
    while (pPacket->size() % 4 != 0) {
        pPacket->append('\0');
    }
    return true;
}

template<typename T>
void appendBigEndian(QByteArray* pPacket, T value) {
    const qsizetype offset = pPacket->size();
    pPacket->resize(offset + sizeof(T));
    qToBigEndian<T>(value, pPacket->data() + offset);
}

} // namespace

DecodeResult Codec::decode(const QByteArray& packet) {
    return Decoder(packet).decode();
}

QByteArray Codec::encodeMessage(const Message& message) {
    if (!message.address.startsWith('/') || message.address.size() < 2) {
        return {};
    }

    QByteArray packet;
    if (!appendString(&packet, message.address)) {
        return {};
    }

    QString typeTags = QStringLiteral(",");
    typeTags.reserve(message.arguments.size() + 1);
    for (const Argument& argument : message.arguments) {
        if (std::holds_alternative<qint32>(argument)) {
            typeTags.append('i');
        } else if (std::holds_alternative<float>(argument)) {
            typeTags.append('f');
        } else {
            typeTags.append('s');
        }
    }
    if (!appendString(&packet, typeTags)) {
        return {};
    }

    for (const Argument& argument : message.arguments) {
        if (const auto* pInteger = std::get_if<qint32>(&argument)) {
            appendBigEndian<qint32>(&packet, *pInteger);
        } else if (const auto* pFloat = std::get_if<float>(&argument)) {
            appendBigEndian<quint32>(&packet, std::bit_cast<quint32>(*pFloat));
        } else if (!appendString(&packet, std::get<QString>(argument))) {
            return {};
        }
    }

    return packet.size() <= kMaxPacketSize ? packet : QByteArray{};
}

QByteArray Codec::encodeImmediateBundle(const QList<Message>& messages) {
    if (messages.size() > kMaxBundleElements) {
        return {};
    }

    QByteArray packet(kBundlePrefix.data(), kBundlePrefix.size());
    appendBigEndian<quint64>(&packet, kImmediateTimetag);
    for (const Message& message : messages) {
        const QByteArray encoded = encodeMessage(message);
        if (encoded.isEmpty() ||
                encoded.size() > std::numeric_limits<qint32>::max()) {
            return {};
        }
        appendBigEndian<quint32>(&packet, encoded.size());
        packet.append(encoded);
        if (packet.size() > kMaxPacketSize) {
            return {};
        }
    }
    return packet;
}

} // namespace mixxx::osc
