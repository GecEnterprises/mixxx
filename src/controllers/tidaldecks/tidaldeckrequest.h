#pragma once

#include <QList>
#include <QMetaType>
#include <QString>
#include <optional>

#include "controllers/osc/oscmessage.h"

namespace mixxx::tidaldecks {

enum class Transport : qint32 {
    Stop = -1,
    Pause = 0,
    Play = 1,
};

enum class DeckActionType {
    HotcueGoto,
    BeatJump,
    LoopIn,
    LoopOut,
    LoopExit,
    LoopRecall,
    Reloop,
    LoopHalve,
    LoopDouble,
};

struct DeckAction {
    DeckActionType type;
    float value{1.0F};
    bool operator==(const DeckAction&) const = default;
};

struct DeckRequest {
    qint32 requestId{0};
    int deckNumber{0};
    std::optional<QString> loadCode;
    std::optional<float> volume;
    std::optional<Transport> transport;
    std::optional<bool> loopEnabled;
    std::optional<float> loopBeats;
    QList<DeckAction> actions;

    bool operator==(const DeckRequest&) const = default;

    static std::optional<DeckRequest> fromOscMessage(
            const mixxx::osc::Message& message,
            QString* pError = nullptr);
};

} // namespace mixxx::tidaldecks

Q_DECLARE_METATYPE(mixxx::tidaldecks::DeckRequest)
