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
    BeatSync,
    PhaseSync,
    TempoSync,
    LoopIn,
    LoopOut,
    LoopExit,
    LoopRecall,
    Reloop,
    LoopHalve,
    LoopDouble,
};

enum class TempoType {
    Bpm,
    Speed,
};

struct TempoSetting {
    TempoType type;
    float value;
    bool operator==(const TempoSetting&) const = default;
};

enum class SyncSetting : qint32 {
    Off = 0,
    On = 1,
    Leader = 2,
};

enum class CrossfadeAssignment : qint32 {
    Left = 0,
    Center = 1,
    Right = 2,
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
    std::optional<TempoSetting> tempo;
    std::optional<SyncSetting> sync;
    std::optional<CrossfadeAssignment> crossfadeAssignment;
    std::optional<float> lowEq;
    std::optional<float> midEq;
    std::optional<float> highEq;
    std::optional<bool> lowKill;
    std::optional<bool> midKill;
    std::optional<bool> highKill;
    QList<DeckAction> actions;

    bool operator==(const DeckRequest&) const = default;

    static std::optional<DeckRequest> fromOscMessage(
            const mixxx::osc::Message& message,
            QString* pError = nullptr);
};

} // namespace mixxx::tidaldecks

Q_DECLARE_METATYPE(mixxx::tidaldecks::DeckRequest)
