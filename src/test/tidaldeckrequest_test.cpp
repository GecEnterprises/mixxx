#include "controllers/tidaldecks/tidaldeckrequest.h"

#include <gtest/gtest.h>

#include "controllers/tidaldecks/tidaldeckadapter.h"

namespace {

mixxx::osc::Message validMessage() {
    return {QStringLiteral("/mixxx/tidal-decks/v2/deck/apply"),
            {qint32{42},
                    qint32{1},
                    QStringLiteral("load"),
                    QStringLiteral("funstu"),
                    QStringLiteral("volume"),
                    0.5F,
                    QStringLiteral("transport"),
                    qint32{1},
                    QStringLiteral("hotcue.goto"),
                    qint32{2},
                    QStringLiteral("beatjump"),
                    -8.0F,
                    QStringLiteral("loop.beats"),
                    4.0F,
                    QStringLiteral("loop.enabled"),
                    qint32{1},
                    QStringLiteral("loop.halve"),
                    qint32{1},
                    QStringLiteral("loop.exit"),
                    qint32{1},
                    QStringLiteral("loop.recall"),
                    qint32{1}}};
}

} // namespace

TEST(TidalDeckRequestTest, ParsesValidRequest) {
    const auto request =
            mixxx::tidaldecks::DeckRequest::fromOscMessage(validMessage());
    ASSERT_TRUE(request);
    EXPECT_EQ(request->requestId, 42);
    EXPECT_EQ(request->deckNumber, 1);
    ASSERT_TRUE(request->loadCode);
    EXPECT_EQ(*request->loadCode, QStringLiteral("funstu"));
    ASSERT_TRUE(request->volume);
    EXPECT_FLOAT_EQ(*request->volume, 0.5F);
    ASSERT_TRUE(request->transport);
    EXPECT_EQ(*request->transport, mixxx::tidaldecks::Transport::Play);
    ASSERT_EQ(request->actions.size(), 5);
    EXPECT_EQ(request->actions[0], (mixxx::tidaldecks::DeckAction{mixxx::tidaldecks::DeckActionType::HotcueGoto, 2}));
    EXPECT_EQ(request->actions[1].type,
            mixxx::tidaldecks::DeckActionType::BeatJump);
    EXPECT_FLOAT_EQ(request->actions[1].value, -8.0F);
    EXPECT_EQ(request->actions[2].type,
            mixxx::tidaldecks::DeckActionType::LoopHalve);
    EXPECT_EQ(request->actions[3].type,
            mixxx::tidaldecks::DeckActionType::LoopExit);
    EXPECT_EQ(request->actions[4].type,
            mixxx::tidaldecks::DeckActionType::LoopRecall);
    EXPECT_EQ(request->loopBeats, 4.0F);
    EXPECT_EQ(request->loopEnabled, true);
}

TEST(TidalDeckRequestTest, ParsesPauseAndStop) {
    auto message = validMessage();
    message.arguments[7] = qint32{0};
    auto request = mixxx::tidaldecks::DeckRequest::fromOscMessage(message);
    ASSERT_TRUE(request);
    ASSERT_TRUE(request->transport);
    EXPECT_EQ(*request->transport, mixxx::tidaldecks::Transport::Pause);

    message.arguments[7] = qint32{-1};
    request = mixxx::tidaldecks::DeckRequest::fromOscMessage(message);
    ASSERT_TRUE(request);
    ASSERT_TRUE(request->transport);
    EXPECT_EQ(*request->transport, mixxx::tidaldecks::Transport::Stop);
}

TEST(TidalDeckRequestTest, ParsesHotcueOnlyPatch) {
    mixxx::osc::Message message{QStringLiteral("/mixxx/tidal-decks/v2/deck/apply"),
            {qint32{9}, qint32{1}, QStringLiteral("hotcue.goto"), qint32{2}}};

    const auto request =
            mixxx::tidaldecks::DeckRequest::fromOscMessage(message);
    ASSERT_TRUE(request);
    EXPECT_FALSE(request->loadCode);
    EXPECT_FALSE(request->volume);
    EXPECT_FALSE(request->transport);
    ASSERT_EQ(request->actions.size(), 1);
    EXPECT_EQ(request->actions[0].type,
            mixxx::tidaldecks::DeckActionType::HotcueGoto);
    EXPECT_EQ(request->actions[0].value, 2);
}

TEST(TidalDeckRequestTest, RejectsWrongTypesAndValues) {
    auto message = validMessage();
    message.arguments[3] = QStringLiteral("Fun Stuff");
    EXPECT_FALSE(mixxx::tidaldecks::DeckRequest::fromOscMessage(message));

    message = validMessage();
    message.arguments[5] = 1.5F;
    EXPECT_FALSE(mixxx::tidaldecks::DeckRequest::fromOscMessage(message));

    message = validMessage();
    message.arguments[7] = qint32{3};
    EXPECT_FALSE(mixxx::tidaldecks::DeckRequest::fromOscMessage(message));

    message = validMessage();
    message.arguments[9] = qint32{37};
    EXPECT_FALSE(mixxx::tidaldecks::DeckRequest::fromOscMessage(message));

    message = validMessage();
    message.arguments[2] = QStringLiteral("unknown.operation");
    EXPECT_FALSE(mixxx::tidaldecks::DeckRequest::fromOscMessage(message));
}

TEST(TidalDeckAdapterTest, ReusesLoadedTrackWithoutPendingLoad) {
    const TrackId requested(QVariant(1));

    EXPECT_EQ(mixxx::tidaldecks::detail::determineLoadAction(
                      requested, requested, TrackId()),
            mixxx::tidaldecks::detail::LoadAction::ReuseLoaded);
}

TEST(TidalDeckAdapterTest, UpdatesRequestWhenSameTrackIsPending) {
    const TrackId requested(QVariant(1));

    EXPECT_EQ(mixxx::tidaldecks::detail::determineLoadAction(
                      requested, TrackId(), requested),
            mixxx::tidaldecks::detail::LoadAction::UpdatePending);
}

TEST(TidalDeckAdapterTest, StartsLoadToReplaceDifferentPendingTrack) {
    const TrackId requested(QVariant(1));
    const TrackId other(QVariant(2));

    EXPECT_EQ(mixxx::tidaldecks::detail::determineLoadAction(
                      requested, requested, other),
            mixxx::tidaldecks::detail::LoadAction::StartLoad);
}

TEST(TidalDeckAdapterTest, WritesPlayOnlyForPausedDeck) {
    using mixxx::tidaldecks::Transport;
    using mixxx::tidaldecks::detail::shouldWritePlay;

    EXPECT_TRUE(shouldWritePlay(Transport::Play, false));
    EXPECT_FALSE(shouldWritePlay(Transport::Play, true));
    EXPECT_FALSE(shouldWritePlay(Transport::Pause, false));
    EXPECT_FALSE(shouldWritePlay(Transport::Stop, false));
}

TEST(TidalDeckAdapterTest, MergesPartialRequestIntoPendingPlan) {
    using mixxx::tidaldecks::DeckRequest;
    using mixxx::tidaldecks::Transport;

    DeckRequest pending;
    pending.deckNumber = 1;
    pending.loadCode = QStringLiteral("funstu");
    pending.transport = Transport::Play;

    DeckRequest patch;
    patch.deckNumber = 1;
    patch.actions.append({mixxx::tidaldecks::DeckActionType::HotcueGoto, 2});

    const DeckRequest merged =
            mixxx::tidaldecks::detail::mergeRequests(pending, patch);
    EXPECT_EQ(merged.loadCode, pending.loadCode);
    EXPECT_EQ(merged.transport, pending.transport);
    EXPECT_EQ(merged.actions, patch.actions);
    EXPECT_FALSE(merged.volume);
}
