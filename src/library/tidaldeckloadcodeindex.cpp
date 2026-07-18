#include "library/tidaldeckloadcodeindex.h"

#include <QCryptographicHash>
#include <QMap>
#include <algorithm>
#include <utility>

namespace mixxx::tidaldecks {
namespace {

QByteArray stableDigest(const LoadCodeTrack& track) {
    QCryptographicHash hash(QCryptographicHash::Sha256);
    hash.addData(track.title.normalized(QString::NormalizationForm_KD).toCaseFolded().toUtf8());
    hash.addData(QByteArrayView("\0", 1));
    hash.addData(track.id.toString().toUtf8());
    return hash.result().toHex();
}

QString normalizedTitle(const QString& title) {
    const QString folded =
            title.normalized(QString::NormalizationForm_KD).toCaseFolded();
    QString normalized;
    normalized.reserve(folded.size());
    for (const QChar character : folded) {
        const ushort value = character.unicode();
        if ((value >= 'a' && value <= 'z') ||
                (value >= '0' && value <= '9')) {
            normalized.append(character);
        }
    }
    return normalized;
}

QString baseCode(const LoadCodeTrack& track) {
    QString code = normalizedTitle(track.title).left(LoadCodeIndex::kCodeLength);
    if (code.size() < LoadCodeIndex::kCodeLength) {
        code.append(QString::fromLatin1(stableDigest(track)).left(LoadCodeIndex::kCodeLength - code.size()));
    }
    return code;
}

QString collisionCode(const LoadCodeTrack& track,
        const QString& base,
        int suffixLength,
        quint32 offset) {
    const quint32 namespaceSize = 1U << (suffixLength * 4);
    bool seedValid = false;
    const quint32 seed = QString::fromLatin1(stableDigest(track).left(8))
                                 .toUInt(&seedValid, 16);
    if (!seedValid) {
        return {};
    }
    const QString suffix =
            QString::number((seed + offset) % namespaceSize, 16)
                    .rightJustified(suffixLength, '0');
    return base.left(LoadCodeIndex::kCodeLength - suffixLength) + suffix;
}

} // namespace

bool LoadCodeIndex::rebuild(QList<LoadCodeTrack> tracks) {
    QHash<TrackId, QString> codeByTrackId;
    QHash<QString, TrackId> trackIdByCode;
    QMap<QString, QList<LoadCodeTrack>> tracksByBaseCode;

    std::sort(tracks.begin(), tracks.end(), [](const auto& left, const auto& right) {
        return left.id < right.id;
    });
    for (const auto& track : std::as_const(tracks)) {
        if (!track.id.isValid() || codeByTrackId.contains(track.id)) {
            return false;
        }
        // Reserve the ID while validating duplicates. Its code is replaced
        // during assignment below.
        codeByTrackId.insert(track.id, {});
        tracksByBaseCode[baseCode(track)].append(track);
    }

    codeByTrackId.clear();
    QList<LoadCodeTrack> collisions;
    for (auto group = tracksByBaseCode.cbegin(); group != tracksByBaseCode.cend(); ++group) {
        const auto& primary = group.value().first();
        codeByTrackId.insert(primary.id, group.key());
        trackIdByCode.insert(group.key(), primary.id);
        collisions.append(group.value().sliced(1));
    }

    for (const auto& track : std::as_const(collisions)) {
        const QString base = baseCode(track);
        bool assigned = false;
        for (int suffixLength = 2;
                suffixLength <= kCodeLength && !assigned;
                ++suffixLength) {
            const quint32 namespaceSize = 1U << (suffixLength * 4);
            for (quint32 offset = 0; offset < namespaceSize; ++offset) {
                const QString code = collisionCode(track, base, suffixLength, offset);
                if (!code.isEmpty() && !trackIdByCode.contains(code)) {
                    codeByTrackId.insert(track.id, code);
                    trackIdByCode.insert(code, track.id);
                    assigned = true;
                    break;
                }
            }
        }
        if (!assigned) {
            return false;
        }
    }

    m_codeByTrackId = std::move(codeByTrackId);
    m_trackIdByCode = std::move(trackIdByCode);
    return true;
}

QString LoadCodeIndex::codeForTrack(TrackId trackId) const {
    return m_codeByTrackId.value(trackId);
}

TrackId LoadCodeIndex::trackForCode(const QString& code) const {
    return m_trackIdByCode.value(code.trimmed().toLower());
}

qsizetype LoadCodeIndex::size() const {
    return m_codeByTrackId.size();
}

} // namespace mixxx::tidaldecks
