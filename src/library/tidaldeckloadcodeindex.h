#pragma once

#include <QHash>
#include <QList>
#include <QString>

#include "track/trackid.h"

namespace mixxx::tidaldecks {

struct LoadCodeTrack {
    TrackId id;
    QString title;
};

/// Runtime-only bidirectional index for TidalDecks load codes.
///
/// Codes are always six lowercase ASCII alphanumeric characters. The index
/// owns no track metadata and performs no persistence.
class LoadCodeIndex final {
  public:
    static constexpr int kCodeLength = 6;

    /// Replaces the index contents. Returns false for duplicate/invalid track
    /// IDs or if the six-character namespace cannot resolve a collision.
    bool rebuild(QList<LoadCodeTrack> tracks);

    QString codeForTrack(TrackId trackId) const;
    TrackId trackForCode(const QString& code) const;
    qsizetype size() const;

  private:
    QHash<TrackId, QString> m_codeByTrackId;
    QHash<QString, TrackId> m_trackIdByCode;
};

} // namespace mixxx::tidaldecks
