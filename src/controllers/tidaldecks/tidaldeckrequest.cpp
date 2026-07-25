#include "controllers/tidaldecks/tidaldeckrequest.h"

#include <cmath>

#include "util/defs.h"

namespace mixxx::tidaldecks {
namespace {

constexpr auto kV2Address = "/mixxx/tidal-decks/v2/deck/apply";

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
    if (message.address != QLatin1String(kV2Address)) {
        setError(pError, QStringLiteral("unexpected address"));
        return std::nullopt;
    }
    if (message.arguments.size() < 4 || message.arguments.size() % 2 != 0 ||
            !std::holds_alternative<qint32>(message.arguments[0]) ||
            !std::holds_alternative<qint32>(message.arguments[1])) {
        setError(pError, QStringLiteral("expected request ID, deck, and operation pairs"));
        return std::nullopt;
    }
    DeckRequest request;
    request.requestId = std::get<qint32>(message.arguments[0]);
    request.deckNumber = std::get<qint32>(message.arguments[1]);
    if (request.deckNumber < 1) {
        setError(pError, QStringLiteral("deck number must be positive"));
        return std::nullopt;
    }
    for (qsizetype index = 2; index < message.arguments.size(); index += 2) {
        if (!std::holds_alternative<QString>(message.arguments[index])) {
            setError(pError, QStringLiteral("operation name must be a string"));
            return std::nullopt;
        }
        const QString name = std::get<QString>(message.arguments[index]);
        const auto& value = message.arguments[index + 1];
        if (name == QStringLiteral("load") && std::holds_alternative<QString>(value)) {
            const QString code = std::get<QString>(value);
            if (!isLoadCode(code)) {
                setError(pError, QStringLiteral("invalid Load Code"));
                return std::nullopt;
            }
            request.loadCode = code;
        } else if (name == QStringLiteral("volume") && std::holds_alternative<float>(value)) {
            const float volume = std::get<float>(value);
            if (!std::isfinite(volume) || volume < 0.0F || volume > 1.0F) {
                setError(pError, QStringLiteral("volume must be finite and between 0 and 1"));
                return std::nullopt;
            }
            request.volume = volume;
        } else if (name == QStringLiteral("transport") && std::holds_alternative<qint32>(value)) {
            const qint32 transport = std::get<qint32>(value);
            if (transport < -1 || transport > 1) {
                setError(pError, QStringLiteral("invalid transport"));
                return std::nullopt;
            }
            request.transport = static_cast<Transport>(transport);
        } else if (name == QStringLiteral("loop.enabled") && std::holds_alternative<qint32>(value)) {
            const qint32 enabled = std::get<qint32>(value);
            if (enabled != 0 && enabled != 1) {
                setError(pError, QStringLiteral("loop.enabled must be 0 or 1"));
                return std::nullopt;
            }
            request.loopEnabled = enabled == 1;
        } else if (name == QStringLiteral("loop.beats") && std::holds_alternative<float>(value)) {
            const float beats = std::get<float>(value);
            if (!std::isfinite(beats) || beats <= 0.0F || beats > 512.0F) {
                setError(pError, QStringLiteral("loop.beats must be greater than 0 and at most 512"));
                return std::nullopt;
            }
            request.loopBeats = beats;
        } else if (name == QStringLiteral("beatjump") && std::holds_alternative<float>(value)) {
            const float beats = std::get<float>(value);
            if (!std::isfinite(beats) || std::abs(beats) < 1.0F / 32.0F ||
                    std::abs(beats) > 512.0F) {
                setError(pError, QStringLiteral("invalid beatjump size"));
                return std::nullopt;
            }
            request.actions.append(DeckAction{DeckActionType::BeatJump, beats});
        } else if ((name == QStringLiteral("tempo.bpm") ||
                           name == QStringLiteral("tempo.speed")) &&
                std::holds_alternative<float>(value)) {
            const float tempo = std::get<float>(value);
            const bool bpm = name == QStringLiteral("tempo.bpm");
            if (!std::isfinite(tempo) || (bpm ? tempo < 1.0F || tempo > 200.0F : tempo < 0.01F || tempo > 4.0F)) {
                setError(pError, QStringLiteral("invalid tempo value"));
                return std::nullopt;
            }
            request.tempo = TempoSetting{bpm ? TempoType::Bpm : TempoType::Speed, tempo};
        } else if (name == QStringLiteral("sync.mode") &&
                std::holds_alternative<qint32>(value)) {
            const qint32 mode = std::get<qint32>(value);
            if (mode < 0 || mode > 2) {
                setError(pError, QStringLiteral("invalid sync mode"));
                return std::nullopt;
            }
            request.sync = static_cast<SyncSetting>(mode);
        } else if (name == QStringLiteral("crossfade.assignment") &&
                std::holds_alternative<qint32>(value)) {
            const qint32 assignment = std::get<qint32>(value);
            if (assignment < 0 || assignment > 2) {
                setError(pError, QStringLiteral("invalid crossfader assignment"));
                return std::nullopt;
            }
            request.crossfadeAssignment =
                    static_cast<CrossfadeAssignment>(assignment);
        } else if ((name == QStringLiteral("eq.low") ||
                           name == QStringLiteral("eq.mid") ||
                           name == QStringLiteral("eq.high")) &&
                std::holds_alternative<float>(value)) {
            const float parameter = std::get<float>(value);
            if (!std::isfinite(parameter) || parameter < 0.0F || parameter > 1.0F) {
                setError(pError, QStringLiteral("EQ parameter must be between 0 and 1"));
                return std::nullopt;
            }
            if (name == QStringLiteral("eq.low"))
                request.lowEq = parameter;
            else if (name == QStringLiteral("eq.mid"))
                request.midEq = parameter;
            else
                request.highEq = parameter;
        } else if ((name == QStringLiteral("eq.low.kill") ||
                           name == QStringLiteral("eq.mid.kill") ||
                           name == QStringLiteral("eq.high.kill")) &&
                std::holds_alternative<qint32>(value)) {
            const qint32 enabled = std::get<qint32>(value);
            if (enabled != 0 && enabled != 1) {
                setError(pError, QStringLiteral("EQ kill must be 0 or 1"));
                return std::nullopt;
            }
            if (name == QStringLiteral("eq.low.kill"))
                request.lowKill = enabled == 1;
            else if (name == QStringLiteral("eq.mid.kill"))
                request.midKill = enabled == 1;
            else
                request.highKill = enabled == 1;
        } else if (std::holds_alternative<qint32>(value)) {
            const int actionValue = std::get<qint32>(value);
            std::optional<DeckActionType> type;
            if (name == QStringLiteral("hotcue.goto"))
                type = DeckActionType::HotcueGoto;
            else if (name == QStringLiteral("sync.beat"))
                type = DeckActionType::BeatSync;
            else if (name == QStringLiteral("sync.phase"))
                type = DeckActionType::PhaseSync;
            else if (name == QStringLiteral("sync.tempo"))
                type = DeckActionType::TempoSync;
            else if (name == QStringLiteral("loop.in"))
                type = DeckActionType::LoopIn;
            else if (name == QStringLiteral("loop.out"))
                type = DeckActionType::LoopOut;
            else if (name == QStringLiteral("loop.exit"))
                type = DeckActionType::LoopExit;
            else if (name == QStringLiteral("loop.recall"))
                type = DeckActionType::LoopRecall;
            else if (name == QStringLiteral("loop.reloop"))
                type = DeckActionType::Reloop;
            else if (name == QStringLiteral("loop.halve"))
                type = DeckActionType::LoopHalve;
            else if (name == QStringLiteral("loop.double"))
                type = DeckActionType::LoopDouble;
            if (!type || (type == DeckActionType::HotcueGoto ? actionValue < 1 || actionValue > kMaxNumberOfHotcues : actionValue != 1)) {
                setError(pError, QStringLiteral("invalid or unsupported operation %1").arg(name));
                return std::nullopt;
            }
            request.actions.append(DeckAction{*type, static_cast<float>(actionValue)});
        } else {
            setError(pError, QStringLiteral("invalid or unsupported operation %1").arg(name));
            return std::nullopt;
        }
    }
    return request;
}

} // namespace mixxx::tidaldecks
