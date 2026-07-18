#include "controllers/tidaldecks/tidaldeckrequest.h"

#include <cmath>

#include "util/defs.h"

namespace mixxx::tidaldecks {
namespace {

constexpr auto kAddress = "/mixxx/tidal-decks/v1/deck/apply";

void setError(QString* pError, const QString& error) {
    if (pError) {
        *pError = error;
    }
}

bool isLoadCode(const QString& value) {
    if (value.size() != 6) {
        return false;
    }
    for (const QChar character : value) {
        const ushort code = character.unicode();
        if (!((code >= 'a' && code <= 'z') ||
                    (code >= '0' && code <= '9'))) {
            return false;
        }
    }
    return true;
}

} // namespace

std::optional<DeckRequest> DeckRequest::fromOscMessage(
        const mixxx::osc::Message& message,
        QString* pError) {
    if (message.address != QLatin1String(kAddress)) {
        setError(pError, QStringLiteral("unexpected address"));
        return std::nullopt;
    }
    if (message.arguments.size() != 5 ||
            !std::holds_alternative<qint32>(message.arguments[0]) ||
            !std::holds_alternative<QString>(message.arguments[1]) ||
            !std::holds_alternative<float>(message.arguments[2]) ||
            !std::holds_alternative<qint32>(message.arguments[3]) ||
            !std::holds_alternative<qint32>(message.arguments[4])) {
        setError(pError, QStringLiteral("expected argument types ,isfii"));
        return std::nullopt;
    }

    DeckRequest request;
    request.deckNumber = std::get<qint32>(message.arguments[0]);
    const QString loadCode = std::get<QString>(message.arguments[1]);
    const float volume = std::get<float>(message.arguments[2]);
    const qint32 transport = std::get<qint32>(message.arguments[3]);
    const qint32 hotcue = std::get<qint32>(message.arguments[4]);

    if (request.deckNumber < 1) {
        setError(pError, QStringLiteral("deck number must be positive"));
        return std::nullopt;
    }
    if (!loadCode.isEmpty() && !isLoadCode(loadCode)) {
        setError(pError,
                QStringLiteral("Load Code must be six lowercase ASCII letters or digits"));
        return std::nullopt;
    }
    if (!std::isfinite(volume) ||
            (volume != -1.0F && (volume < 0.0F || volume > 1.0F))) {
        setError(pError,
                QStringLiteral("volume must be -1 or finite and between 0 and 1"));
        return std::nullopt;
    }
    if (transport < static_cast<qint32>(Transport::Stop) || transport > 2) {
        setError(pError, QStringLiteral("transport must be -1, 0, 1, or 2"));
        return std::nullopt;
    }
    if (hotcue < 0 || hotcue > kMaxNumberOfHotcues) {
        setError(pError,
                QStringLiteral("hotcue must be 0 or between 1 and %1")
                        .arg(kMaxNumberOfHotcues));
        return std::nullopt;
    }

    if (!loadCode.isEmpty()) {
        request.loadCode = loadCode;
    }
    if (volume >= 0.0F) {
        request.volume = volume;
    }
    if (transport != 2) {
        request.transport = static_cast<Transport>(transport);
    }
    if (hotcue != 0) {
        request.hotcue = hotcue;
    }
    if (!request.loadCode && !request.volume && !request.transport &&
            !request.hotcue) {
        setError(pError, QStringLiteral("at least one deck operation is required"));
        return std::nullopt;
    }
    return request;
}

} // namespace mixxx::tidaldecks
