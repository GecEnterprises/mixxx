#pragma once

#include <QHash>
#include <QObject>
#include <memory>

#include "controllers/tidaldecks/tidaldeckrequest.h"
#include "track/track_decl.h"
#include "track/trackid.h"

class BaseTrackPlayer;
class ControllerManager;
class PlayerManager;
class TrackCollectionManager;

namespace mixxx::tidaldecks {

namespace detail {

enum class LoadAction {
    ReuseLoaded,
    UpdatePending,
    StartLoad,
};

LoadAction determineLoadAction(
        TrackId requestedTrackId,
        TrackId loadedTrackId,
        TrackId pendingTrackId);
DeckRequest mergeRequests(DeckRequest base, const DeckRequest& patch);
bool shouldWritePlay(Transport transport, bool isPlaying);

} // namespace detail

class Adapter final : public QObject {
    Q_OBJECT
  public:
    Adapter(QObject* pParent,
            std::shared_ptr<ControllerManager> pControllerManager,
            TrackCollectionManager* pTrackCollectionManager,
            PlayerManager* pPlayerManager);

  private:
    struct PendingRequest {
        TrackId trackId;
        DeckRequest request;
    };

    void applyRequest(const DeckRequest& request);
    void applyControls(int deckNumber, const DeckRequest& request);
    void finishRequest(int deckNumber, const TrackPointer& pTrack);
    void report(bool accepted, const QString& summary);

    const std::shared_ptr<ControllerManager> m_pControllerManager;
    TrackCollectionManager* const m_pTrackCollectionManager;
    PlayerManager* const m_pPlayerManager;
    QHash<int, PendingRequest> m_pendingByDeck;
};

} // namespace mixxx::tidaldecks
