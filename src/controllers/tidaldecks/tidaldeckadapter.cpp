#include "controllers/tidaldecks/tidaldeckadapter.h"

#include "control/controlproxy.h"
#include "controllers/controllermanager.h"
#include "library/trackcollectionmanager.h"
#include "mixer/basetrackplayer.h"
#include "mixer/playermanager.h"
#include "moc_tidaldeckadapter.cpp"
#include "track/track.h"

namespace mixxx::tidaldecks {

namespace detail {

LoadAction determineLoadAction(
        TrackId requestedTrackId,
        TrackId loadedTrackId,
        TrackId pendingTrackId) {
    if (pendingTrackId.isValid() && pendingTrackId == requestedTrackId) {
        return LoadAction::UpdatePending;
    }
    if (!pendingTrackId.isValid() && loadedTrackId.isValid() &&
            loadedTrackId == requestedTrackId) {
        return LoadAction::ReuseLoaded;
    }
    return LoadAction::StartLoad;
}

DeckRequest mergeRequests(DeckRequest base, const DeckRequest& patch) {
    if (patch.loadCode) {
        base.loadCode = patch.loadCode;
    }
    if (patch.volume) {
        base.volume = patch.volume;
    }
    if (patch.transport) {
        base.transport = patch.transport;
    }
    if (patch.loopEnabled) {
        base.loopEnabled = patch.loopEnabled;
    }
    if (patch.loopBeats) {
        base.loopBeats = patch.loopBeats;
    }
    if (patch.tempo) {
        base.tempo = patch.tempo;
    }
    if (patch.sync) {
        base.sync = patch.sync;
    }
    if (patch.crossfadeAssignment) {
        base.crossfadeAssignment = patch.crossfadeAssignment;
    }
    if (patch.lowEq)
        base.lowEq = patch.lowEq;
    if (patch.midEq)
        base.midEq = patch.midEq;
    if (patch.highEq)
        base.highEq = patch.highEq;
    if (patch.lowKill)
        base.lowKill = patch.lowKill;
    if (patch.midKill)
        base.midKill = patch.midKill;
    if (patch.highKill)
        base.highKill = patch.highKill;
    base.actions.append(patch.actions);
    return base;
}

bool shouldWritePlay(Transport transport, bool isPlaying) {
    return transport == Transport::Play && !isPlaying;
}

} // namespace detail

Adapter::Adapter(QObject* pParent,
        std::shared_ptr<ControllerManager> pControllerManager,
        TrackCollectionManager* pTrackCollectionManager,
        PlayerManager* pPlayerManager)
        : QObject(pParent),
          m_pControllerManager(std::move(pControllerManager)),
          m_pTrackCollectionManager(pTrackCollectionManager),
          m_pPlayerManager(pPlayerManager) {
    connect(m_pControllerManager.get(),
            &ControllerManager::tidalDecksDeckRequest,
            this,
            &Adapter::applyRequest);

    for (int deckIndex = 0;
            deckIndex < m_pPlayerManager->numberOfDecks();
            ++deckIndex) {
        if (BaseTrackPlayer* pDeck = m_pPlayerManager->getDeckBase(deckIndex)) {
            const int deckNumber = deckIndex + 1;
            connect(pDeck,
                    &BaseTrackPlayer::newTrackLoaded,
                    this,
                    [this, deckNumber](const TrackPointer& pTrack) {
                        finishRequest(deckNumber, pTrack);
                    });
        }
    }
}

void Adapter::applyRequest(const DeckRequest& request) {
    if (request.deckNumber > m_pPlayerManager->numberOfDecks()) {
        report(false,
                tr("TidalDecks rejected deck %1: deck is not available")
                        .arg(request.deckNumber));
        return;
    }

    BaseTrackPlayer* pDeck =
            m_pPlayerManager->getDeckBase(request.deckNumber - 1);
    if (!pDeck) {
        report(false,
                tr("TidalDecks rejected deck %1: player is unavailable")
                        .arg(request.deckNumber));
        return;
    }

    auto pending = m_pendingByDeck.find(request.deckNumber);
    if (!request.loadCode) {
        if (pending != m_pendingByDeck.end()) {
            pending->request = detail::mergeRequests(pending->request, request);
            report(true,
                    tr("TidalDecks updated pending controls on deck %1")
                            .arg(request.deckNumber));
        } else {
            applyControls(request.deckNumber, request);
        }
        return;
    }

    const TrackId trackId =
            m_pTrackCollectionManager->tidalDecksLoadCodeIndex().trackForCode(
                    *request.loadCode);
    if (!trackId.isValid()) {
        report(false,
                tr("TidalDecks rejected Load Code %1: track not found")
                        .arg(*request.loadCode));
        return;
    }
    const TrackPointer pLoadedTrack = pDeck->getLoadedTrack();
    const TrackId pendingTrackId = pending == m_pendingByDeck.end()
            ? TrackId()
            : pending->trackId;
    const TrackId loadedTrackId = pLoadedTrack ? pLoadedTrack->getId() : TrackId();
    switch (detail::determineLoadAction(
            trackId, loadedTrackId, pendingTrackId)) {
    case detail::LoadAction::UpdatePending:
        pending->request = detail::mergeRequests(pending->request, request);
        report(true,
                tr("TidalDecks updated pending %1 on deck %2; load already in progress")
                        .arg(*request.loadCode)
                        .arg(request.deckNumber));
        return;
    case detail::LoadAction::ReuseLoaded:
        report(true,
                tr("TidalDecks reusing %1 already loaded on deck %2")
                        .arg(*request.loadCode)
                        .arg(request.deckNumber));
        applyControls(request.deckNumber, request);
        return;
    case detail::LoadAction::StartLoad:
        break;
    }

    TrackPointer pTrack = m_pTrackCollectionManager->getTrackById(trackId);
    if (!pTrack) {
        report(false,
                tr("TidalDecks rejected Load Code %1: track could not be opened")
                        .arg(*request.loadCode));
        return;
    }
    const DeckRequest pendingRequest = pending == m_pendingByDeck.end()
            ? request
            : detail::mergeRequests(pending->request, request);
    m_pendingByDeck.insert(
            request.deckNumber, PendingRequest{trackId, pendingRequest});
    report(true,
            tr("TidalDecks loading %1 to deck %2")
                    .arg(*request.loadCode)
                    .arg(request.deckNumber));
#ifdef __STEM__
    pDeck->slotLoadTrack(pTrack, mixxx::StemChannelSelection(), false);
#else
    pDeck->slotLoadTrack(pTrack, false);
#endif
}

void Adapter::applyControls(int deckNumber, const DeckRequest& request) {
    const QString group = PlayerManager::groupForDeck(deckNumber - 1);
    if (request.volume) {
        ControlProxy volume(group, QStringLiteral("volume"), this);
        volume.set(*request.volume);
    }

    if (request.loopBeats) {
        ControlProxy beatloopSize(group, QStringLiteral("beatloop_size"), this);
        if (beatloopSize.get() != *request.loopBeats) {
            beatloopSize.set(*request.loopBeats);
        }
        ControlProxy loopEnabled(group, QStringLiteral("loop_enabled"), this);
        if (!loopEnabled.toBool()) {
            ControlProxy activate(group, QStringLiteral("beatloop_activate"), this);
            activate.set(1.0);
            activate.set(0.0);
        }
    }
    if (request.loopEnabled) {
        ControlProxy loopEnabled(group, QStringLiteral("loop_enabled"), this);
        if (loopEnabled.toBool() != *request.loopEnabled) {
            loopEnabled.set(*request.loopEnabled ? 1.0 : 0.0);
        }
    }
    if (request.tempo) {
        const QString key = request.tempo->type == TempoType::Bpm
                ? QStringLiteral("bpm")
                : QStringLiteral("rate_ratio");
        ControlProxy tempo(group, key, this);
        if (tempo.get() != request.tempo->value) {
            tempo.set(request.tempo->value);
        }
    }
    if (request.sync) {
        if (*request.sync == SyncSetting::Leader) {
            ControlProxy leader(group, QStringLiteral("sync_leader"), this);
            if (!leader.toBool()) {
                leader.set(1.0);
            }
        } else {
            const bool enabled = *request.sync == SyncSetting::On;
            ControlProxy syncEnabled(group, QStringLiteral("sync_enabled"), this);
            if (syncEnabled.toBool() != enabled) {
                syncEnabled.set(enabled ? 1.0 : 0.0);
            }
        }
    }
    if (request.crossfadeAssignment) {
        ControlProxy orientation(group, QStringLiteral("orientation"), this);
        const auto assignment =
                static_cast<qint32>(*request.crossfadeAssignment);
        if (orientation.get() != assignment) {
            orientation.set(assignment);
        }
    }
    const auto applyEq = [this, &group](const QString& key, const std::optional<float>& value) {
        if (!value) {
            return;
        }
        ControlProxy control(group, key, this);
        if (control.getParameter() != *value) {
            control.setParameter(*value);
        }
    };
    applyEq(QStringLiteral("filterLow"), request.lowEq);
    applyEq(QStringLiteral("filterMid"), request.midEq);
    applyEq(QStringLiteral("filterHigh"), request.highEq);

    const auto applyKill = [this, &group](const QString& key, const std::optional<bool>& value) {
        if (!value) {
            return;
        }
        ControlProxy control(group, key, this);
        if (control.toBool() != *value) {
            control.set(*value ? 1.0 : 0.0);
        }
    };
    applyKill(QStringLiteral("filterLowKill"), request.lowKill);
    applyKill(QStringLiteral("filterMidKill"), request.midKill);
    applyKill(QStringLiteral("filterHighKill"), request.highKill);

    bool hotcueAvailable = true;
    for (const DeckAction& action : request.actions) {
        if (action.type == DeckActionType::HotcueGoto) {
            const int hotcue = static_cast<int>(action.value);
            ControlProxy hotcueEnabled(group,
                    QStringLiteral("hotcue_%1_enabled").arg(hotcue),
                    this);
            const bool thisHotcueAvailable = hotcueEnabled.toBool();
            hotcueAvailable = hotcueAvailable && thisHotcueAvailable;
            if (thisHotcueAvailable) {
                ControlProxy hotcueGoto(group,
                        QStringLiteral("hotcue_%1_goto").arg(hotcue),
                        this);
                hotcueGoto.set(1.0);
                hotcueGoto.set(0.0);
            }
            continue;
        }
        if (action.type == DeckActionType::BeatJump) {
            ControlProxy beatjump(group, QStringLiteral("beatjump"), this);
            beatjump.set(action.value);
            beatjump.set(0.0);
            continue;
        }
        if (action.type == DeckActionType::BeatSync ||
                action.type == DeckActionType::PhaseSync ||
                action.type == DeckActionType::TempoSync) {
            const QString key = action.type == DeckActionType::BeatSync
                    ? QStringLiteral("beatsync")
                    : action.type == DeckActionType::PhaseSync
                    ? QStringLiteral("beatsync_phase")
                    : QStringLiteral("beatsync_tempo");
            ControlProxy syncAction(group, key, this);
            syncAction.set(1.0);
            syncAction.set(0.0);
            continue;
        }
        QString key;
        switch (action.type) {
        case DeckActionType::LoopIn:
            key = QStringLiteral("loop_in");
            break;
        case DeckActionType::LoopOut:
            key = QStringLiteral("loop_out");
            break;
        case DeckActionType::LoopExit:
            key = QStringLiteral("loop_exit");
            break;
        case DeckActionType::LoopRecall: {
            ControlProxy loopEnabled(group, QStringLiteral("loop_enabled"), this);
            if (!loopEnabled.toBool()) {
                ControlProxy recall(group, QStringLiteral("reloop_toggle"), this);
                recall.set(1.0);
                recall.set(0.0);
            }
            continue;
        }
        case DeckActionType::Reloop:
            key = QStringLiteral("reloop_toggle");
            break;
        case DeckActionType::LoopHalve:
            key = QStringLiteral("loop_halve");
            break;
        case DeckActionType::LoopDouble:
            key = QStringLiteral("loop_double");
            break;
        case DeckActionType::HotcueGoto:
        case DeckActionType::BeatJump:
        case DeckActionType::BeatSync:
        case DeckActionType::PhaseSync:
        case DeckActionType::TempoSync:
            break;
        }
        ControlProxy control(group, key, this);
        control.set(1.0);
        control.set(0.0);
    }

    if (request.transport) {
        switch (*request.transport) {
        case Transport::Play: {
            ControlProxy play(group, QStringLiteral("play"), this);
            if (detail::shouldWritePlay(*request.transport, play.toBool())) {
                play.set(1.0);
            }
            break;
        }
        case Transport::Pause: {
            ControlProxy play(group, QStringLiteral("play"), this);
            if (play.toBool()) {
                ControlProxy stop(group, QStringLiteral("stop"), this);
                stop.set(1.0);
                stop.set(0.0);
            }
            break;
        }
        case Transport::Stop: {
            ControlProxy startStop(group, QStringLiteral("start_stop"), this);
            startStop.set(1.0);
            startStop.set(0.0);
            break;
        }
        }
    }

    report(true,
            tr("TidalDecks applied request %1 to deck %2%3")
                    .arg(request.requestId)
                    .arg(deckNumber)
                    .arg(hotcueAvailable
                                    ? QString()
                                    : tr(" (hotcue missing; skipped)")));
}

void Adapter::finishRequest(int deckNumber, const TrackPointer& pTrack) {
    const auto pending = m_pendingByDeck.constFind(deckNumber);
    if (pending == m_pendingByDeck.cend() || !pTrack ||
            pTrack->getId() != pending->trackId) {
        return;
    }
    const DeckRequest request = pending->request;
    m_pendingByDeck.remove(deckNumber);
    applyControls(deckNumber, request);
}

void Adapter::report(bool accepted, const QString& summary) {
    m_pControllerManager->reportOscActivity(
            mixxx::osc::ActivityEntry{QDateTime::currentDateTime(),
                    mixxx::osc::ActivityDirection::Inbound,
                    accepted,
                    summary});
}

} // namespace mixxx::tidaldecks
