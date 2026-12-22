#include <gtest/gtest.h>

#include <QDir>
#include <QTemporaryDir>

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
