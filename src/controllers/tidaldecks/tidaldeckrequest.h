#pragma once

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

struct DeckRequest {
    int deckNumber{0};
    std::optional<QString> loadCode;
    std::optional<float> volume;
    std::optional<Transport> transport;
    std::optional<int> hotcue;

    bool operator==(const DeckRequest&) const = default;

    static std::optional<DeckRequest> fromOscMessage(
            const mixxx::osc::Message& message,
            QString* pError = nullptr);
};

} // namespace mixxx::tidaldecks

Q_DECLARE_METATYPE(mixxx::tidaldecks::DeckRequest)
