#include <gtest/gtest.h>

#include <QDir>
#include <QTemporaryDir>

#include "platform/featuredrive_gate.h"
#include "platform/screengrab_gate.h"

using screengrab::Screen;

TEST(ScreenGrabTest, EachNamedScreenMakesItsFileInTheDirectory)
{
    QTemporaryDir dir;
    for (const char* name :
         {"consent", "dashboard", "diagnostics", "connect", "live", "drive"}) {
        const auto r = screengrab::requestFrom(dir.path(), name);
        EXPECT_NE(r.screen, Screen::None) << name;
        EXPECT_FALSE(r.unknown) << name;
        EXPECT_EQ(r.file, QDir(dir.path()).filePath(QString(name) + ".png"));
    }
}

TEST(ScreenGrabTest, AnUnknownNameAsksForNoFile)
{
    QTemporaryDir dir;
    const auto r = screengrab::requestFrom(dir.path(), "settings");
    EXPECT_EQ(r.screen, Screen::None);
    EXPECT_TRUE(r.unknown);
    EXPECT_TRUE(r.file.isEmpty());
    EXPECT_TRUE(QDir(dir.path()).isEmpty());
}

TEST(ScreenGrabTest, EachPageScreenNamesTheObjectThatMustBeShown)
{
    EXPECT_STREQ(screengrab::pageObjectName(Screen::Dashboard), "dashboardPage");
    EXPECT_STREQ(screengrab::pageObjectName(Screen::Diagnostics), "diagnosticsPage");
    EXPECT_STREQ(screengrab::pageObjectName(Screen::Connect), "settingsPage");
    EXPECT_STREQ(screengrab::pageObjectName(Screen::Consent), "");
}

TEST(ScreenGrabTest, ASizeIsWidthXHeightOrNothing)
{
    EXPECT_EQ(screengrab::sizeFrom("360x800"), QSize(360, 800));
    for (const char* bad : {"", "360", "360x", "x800", "0x800", "ax800", "1x2x3"})
        EXPECT_FALSE(screengrab::sizeFrom(bad).isValid()) << bad;
}

TEST(ScreenGrabTest, NeitherVariableAloneAsksForAnything)
{
    const auto noDir = screengrab::requestFrom("", "dashboard");
    const auto noName = screengrab::requestFrom("somewhere", "");
    EXPECT_EQ(noDir.screen, Screen::None);
    EXPECT_FALSE(noDir.unknown);
    EXPECT_EQ(noName.screen, Screen::None);
    EXPECT_FALSE(noName.unknown);
}

TEST(FeatureDriveGateTest, OnlyAMockAReplayOrTheFakeDllIsDriven)
{
    for (const char* ok : {"mock://demo", "replay://C:/r/a.havnerec",
                           "j2534://C:/b/tests/Release/fake_j2534.dll?profile=raw",
                           "j2534:///b/tests/libfake_j2534.so", "j2534:///b/libfake_j2534.dylib",
                           "j2534://C:/b/Fake_J2534.DLL"})
        EXPECT_TRUE(featuredrive::uriAllowed(ok)) << ok;
    for (const char* bad : {"", "elm327://COM5", "j2534://C:/Program Files/OBDX/obdx.dll",
                            "j2534://C:/x/fake_j2534.exe", "j2534://C:/x/notfake_j2534.dll",
                            "socketcan://vcan0", "MOCK://demo", " mock://demo",
                            "j2534://C:/x/obdx.dll?fake_j2534.dll"})
        EXPECT_FALSE(featuredrive::uriAllowed(bad)) << bad;
}

TEST(FeatureDriveGateTest, AMapKeyMatchesItsObjectNames)
{
    EXPECT_TRUE(featuredrive::nameMatches("rail_*", "rail_live"));
    EXPECT_TRUE(featuredrive::nameMatches("a*b|c*", "cx"));
    EXPECT_TRUE(featuredrive::nameMatches("p*q*", "p1q2"));
    EXPECT_TRUE(featuredrive::nameMatches("exact", "exact"));
    EXPECT_FALSE(featuredrive::nameMatches("exact", "exactly"));
    EXPECT_FALSE(featuredrive::nameMatches("a*b", "ab_"));
    EXPECT_FALSE(featuredrive::nameMatches("ab*ba", "aba"));
    EXPECT_FALSE(featuredrive::nameMatches("", "x"));
    EXPECT_FALSE(featuredrive::nameMatches("*", ""));
}

TEST(FeatureDriveGateTest, TheChannelNeedsANameAndALongToken)
{
    EXPECT_TRUE(featuredrive::channelOn("havne-drive-1", QString(16, 'a')));
    EXPECT_FALSE(featuredrive::channelOn("havne-drive-1", QString(15, 'a')));
    EXPECT_FALSE(featuredrive::channelOn("", QString(32, 'a')));
}
