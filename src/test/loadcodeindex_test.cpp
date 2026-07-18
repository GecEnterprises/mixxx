#include <gtest/gtest.h>

#include <QSet>
#include <QVariant>

#include "library/tidaldeckloadcodeindex.h"

namespace mixxx::tidaldecks {
namespace {

TrackId trackId(int value) {
    return TrackId(QVariant(value));
}

TEST(LoadCodeIndexTest, DerivesReadableNormalizedCode) {
    LoadCodeIndex index;

    ASSERT_TRUE(index.rebuild({{trackId(1), QStringLiteral("Fün Stuff!")}}));

    EXPECT_EQ(index.codeForTrack(trackId(1)), QStringLiteral("funstu"));
    EXPECT_EQ(index.trackForCode(QStringLiteral(" FUNSTU ")), trackId(1));
}

TEST(LoadCodeIndexTest, PadsShortAndSymbolOnlyTitles) {
    LoadCodeIndex index;

    ASSERT_TRUE(index.rebuild({
            {trackId(1), QStringLiteral("Hi")},
            {trackId(2), QStringLiteral("!!!")},
    }));

    EXPECT_EQ(index.codeForTrack(trackId(1)).left(2), QStringLiteral("hi"));
    EXPECT_EQ(index.codeForTrack(trackId(1)).size(), LoadCodeIndex::kCodeLength);
    EXPECT_EQ(index.codeForTrack(trackId(2)).size(), LoadCodeIndex::kCodeLength);
}

TEST(LoadCodeIndexTest, ResolvesCollisionsAndPreservesPrimaryCode) {
    LoadCodeIndex index;

    ASSERT_TRUE(index.rebuild({
            {trackId(20), QStringLiteral("Fun Stuff Extended")},
            {trackId(10), QStringLiteral("Fun Stuff")},
            {trackId(30), QStringLiteral("Fun Stuff Remix")},
    }));

    const QString first = index.codeForTrack(trackId(10));
    const QString second = index.codeForTrack(trackId(20));
    const QString third = index.codeForTrack(trackId(30));
    EXPECT_EQ(first, QStringLiteral("funstu"));
    EXPECT_EQ(QSet<QString>({first, second, third}).size(), 3);
    EXPECT_EQ(second.size(), LoadCodeIndex::kCodeLength);
    EXPECT_EQ(third.size(), LoadCodeIndex::kCodeLength);
    EXPECT_EQ(index.trackForCode(second), trackId(20));
    EXPECT_EQ(index.trackForCode(third), trackId(30));
}

TEST(LoadCodeIndexTest, RebuildReplacesAllRuntimeState) {
    LoadCodeIndex index;
    ASSERT_TRUE(index.rebuild({{trackId(1), QStringLiteral("First Track")}}));
    const QString oldCode = index.codeForTrack(trackId(1));

    ASSERT_TRUE(index.rebuild({{trackId(2), QStringLiteral("Second Track")}}));

    EXPECT_EQ(index.size(), 1);
    EXPECT_TRUE(index.codeForTrack(trackId(1)).isEmpty());
    EXPECT_FALSE(index.trackForCode(oldCode).isValid());
}

TEST(LoadCodeIndexTest, RejectsInvalidAndDuplicateTrackIdsWithoutMutation) {
    LoadCodeIndex index;
    ASSERT_TRUE(index.rebuild({{trackId(1), QStringLiteral("Original")}}));
    const QString originalCode = index.codeForTrack(trackId(1));

    EXPECT_FALSE(index.rebuild({
            {trackId(2), QStringLiteral("Duplicate A")},
            {trackId(2), QStringLiteral("Duplicate B")},
    }));
    EXPECT_EQ(index.codeForTrack(trackId(1)), originalCode);

    EXPECT_FALSE(index.rebuild({{TrackId{}, QStringLiteral("Invalid")}}));
    EXPECT_EQ(index.codeForTrack(trackId(1)), originalCode);
}

} // namespace
} // namespace mixxx::tidaldecks
