#include "ui/imgui/screens/settings/SettingsScreen.h"
#include "app/music/Downloads.h"
#include "app/music/Lyrics.h"
#include "app/player/Player.h"
#include "app/system/AppInfo.h"
#include "app/system/Config.h"
#include "app/system/Paths.h"
#include "app/system/Platform.h"
#include "app/system/ProxyHttp.h"
#include "ui/imgui/panel/Icon.h"
#include "ui/imgui/panel/NewUi.h"
#include "ui/imgui/panel/UiCommon.h"
#include "ui/imgui/panel/UiFont.h"
#include "ui/imgui/panel/UiPageTransition.h"
#include "ui/imgui/panel/UiRender.h"
#include "ui/imgui/panel/UiTheme.h"
#include "ui/imgui/panel/UiWidgets.h"
#include "ui/imgui/screens/lyrics/DesktopLyrics.h"
#include "ui/imgui/screens/player/PlayerBar.h"
#include "ui/imgui/screens/shell/Appearance.h"
#include "ui/imgui/screens/shell/FileDialog.h"
#include "ui/imgui/screens/shell/MainWindow.h"
#include "ui/imgui/screens/shell/Page.h"
#include "ui/imgui/screens/theme/ThemeRuntime.h"
#include "ui/imgui/value/Bind.h"
#include "ui/imgui/widget/NavItemWidget.h"
#include "ui/imgui/widget/SelectWidget.h"
#include "ui/imgui/widget/SwatchWidget.h"
#include "ui/imgui/widget/TextFieldWidget.h"
#include "ui/imgui/widget/ToggleWidget.h"

#include <functional>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace SettingsScreen {

    namespace {
        using Page::FIELD_H;

        constexpr float SELECT_W = 180.0f;
        constexpr float DEVICE_W = 250.0f;
        constexpr float WIDE_FIELD = 320.0f;
        constexpr float SIDE_W = 140.0f;
        constexpr float NAV_ITEM_H = 30.0f;
        constexpr float NAV_STEP = 32.0f;

        enum Section {
            SECTION_PLAYBACK,
            SECTION_LYRICS,
            SECTION_DOWNLOADS,
            SECTION_NETWORK,
            SECTION_LOOK,
            SECTION_ABOUT
        };

        struct Tab {
            int section;
            int glyph;
            const char* label;
        };

        const Tab TABS[] = {{SECTION_PLAYBACK, Icon::PLAY, "播放"},      {SECTION_LYRICS, Icon::LYRICS, "歌词"},
                            {SECTION_DOWNLOADS, Icon::DOWNLOAD, "下载"}, {SECTION_NETWORK, Icon::EXTERNAL, "网络"},
                            {SECTION_LOOK, Icon::PALETTE, "外观"},       {SECTION_ABOUT, Icon::INFO, "关于"}};

        PageTransition sections(SECTION_PLAYBACK);

        float mainX() {
            return Page::left() + SIDE_W + 14.0f;
        }

        float mainW() {
            return Page::right() - mainX();
        }

        void select(const std::string& id, const std::shared_ptr<Choice>& choice, float rowY, bool blocked,
                    float width = SELECT_W) {
            SelectWidget widget(id, choice);
            widget.bounds(Page::controlRight() - width, rowY + Page::FIELD_Y, width, FIELD_H).block(blocked);
            widget.paint();
        }

        void toggle(const std::string& id, std::function<bool()> read, std::function<void(bool)> write, float rowY,
                    bool blocked) {
            auto flag = std::make_shared<FlagBinding>(id, std::move(read), std::move(write));
            ToggleWidget widget(id, flag, true);
            widget.bounds(Page::controlRight() - 30.0f, rowY + (Page::ROW_H - 18.0f) * 0.5f, 30.0f, 18.0f)
                    .hitArea(mainX(), rowY, mainW(), Page::ROW_H)
                    .block(blocked);
            widget.paint();
        }

        void value(const std::string& text, float rowY) {
            float w = UiFont::width(text, UiFont::MEDIUM, UiWidgets::TEXT_CONTROL);
            UiRender::textLine(text, Page::controlRight() - w, rowY, Page::ROW_H, UiTheme::textMuted(), UiFont::MEDIUM,
                               UiWidgets::TEXT_CONTROL);
        }

        bool action(const std::string& id, const std::string& text, int glyph, float rowY, bool blocked) {
            float w = Page::buttonWidth(text, glyph);
            return Page::button(id, text, Page::controlRight() - w, rowY + Page::FIELD_Y, w, false, blocked, glyph,
                                FIELD_H);
        }

        bool configFlag(const char* key, bool fallback) {
            return Config::data().value(key, fallback);
        }

        void setConfigFlag(const char* key, bool on) {
            Config::data()[key] = on;
            Config::save();
        }

        std::vector<std::pair<int, std::string>> qualities() {
            std::vector<std::pair<int, std::string>> out;
            for (int i = 0; i < Player::QUALITY_COUNT; i++) {
                out.emplace_back(i, Player::qualityName((Player::Quality) i));
            }
            return out;
        }

        void cardPage(const std::string& id, int rows, bool covered, const std::function<void(float, bool)>& paint) {
            Page::Scroll body(id, Page::top(), MainWindow::contentBottom() - MainWindow::contentInset() - 14.0f,
                              rows * Page::ROW_H);
            bool outside = body.begin();
            bool blocked = outside || covered;
            float y = body.top - body.offset;
            Page::card(y, rows);
            paint(y, blocked);
            body.end();
        }

        void playbackRows(float y, bool blocked) {
            Page::label("播放音质", y);
            select("settings#quality",
                   ModeBinding::mapped<int>(
                           "settings#quality", [] { return (int) Player::quality(); },
                           [](int value) { Player::setQuality((Player::Quality) value); }, qualities()),
                   y, blocked);
            y += Page::ROW_H;

            Page::label("音乐淡入淡出", y);
            toggle("settings#fade", [] { return Player::fade(); }, [](bool on) { Player::setFade(on); }, y, blocked);
            y += Page::ROW_H;

            Page::label("音量平衡", y);
            toggle(
                    "settings#balance", [] { return Player::volumeBalance(); },
                    [](bool on) { Player::setVolumeBalance(on); }, y, blocked);
            y += Page::ROW_H;

            Page::label("输出设备", y);
            std::vector<std::pair<std::string, std::string>> outputs = {{std::string(), "系统默认"}};
            for (const std::string& name : Player::outputDevices()) {
                outputs.emplace_back(name, name);
            }
            std::string active = Player::outputDevice();
            select("settings#output",
                   ModeBinding::mapped<std::string>(
                           "settings#output", [] { return Player::outputDevice(); },
                           [](const std::string& name) { Player::setOutputDevice(name); }, std::move(outputs),
                           active.empty() ? "系统默认" : active),
                   y, blocked, DEVICE_W);
            y += Page::ROW_H;

            Page::label("界面音效", y);
            toggle(
                    "settings#sounds", [] { return Appearance::uiSounds(); },
                    [](bool on) { Appearance::setUiSounds(on); }, y, blocked);
        }

        void lyricsRows(float y, bool blocked) {
            Page::label("显示歌词翻译", y);
            toggle(
                    "settings#translation", [] { return configFlag("lyricTranslation", true); },
                    [](bool on) { setConfigFlag("lyricTranslation", on); }, y, blocked);
            y += Page::ROW_H;

            Page::label("还原被打码的脏话", y);
            toggle(
                    "settings#fixFuck", [] { return configFlag("fixFuck", true); },
                    [](bool on) {
                        setConfigFlag("fixFuck", on);
                        Lyrics::reload();
                    },
                    y, blocked);
            if (!DesktopLyrics::supported()) {
                return;
            }
            y += Page::ROW_H;

            Page::label("桌面歌词", y);
            toggle(
                    "settings#desktopLyrics", [] { return DesktopLyrics::enabled(); },
                    [](bool on) { DesktopLyrics::setEnabled(on); }, y, blocked);
            y += Page::ROW_H;

            Page::label("桌面歌词显示行数", y);
            select("settings#desktopLines",
                   ModeBinding::mapped<int>(
                           "settings#desktopLines", [] { return DesktopLyrics::lines(); },
                           [](int count) { DesktopLyrics::setLines(count); },
                           {{1, "1 句"}, {2, "2 句"}, {3, "3 句"}, {5, "5 句"}}),
                   y, blocked);
            y += Page::ROW_H;

            Page::label("桌面歌词对齐方式", y);
            select("settings#desktopAlign",
                   ModeBinding::mapped<int>(
                           "settings#desktopAlign", [] { return DesktopLyrics::align(); },
                           [](int value) { DesktopLyrics::setAlign(value); },
                           {{DesktopLyrics::ALIGN_LEFT, "左对齐"},
                            {DesktopLyrics::ALIGN_CENTER, "居中"},
                            {DesktopLyrics::ALIGN_RIGHT, "右对齐"}}),
                   y, blocked);
            y += Page::ROW_H;

            Page::label("锁定桌面歌词", y);
            toggle(
                    "settings#desktopLocked", [] { return DesktopLyrics::locked(); },
                    [](bool on) { DesktopLyrics::setLocked(on); }, y, blocked);
        }

        void networkRows(float y, bool blocked) {
            Page::label("境外服务使用系统代理", y);
            toggle(
                    "settings#systemProxy", [] { return ProxyHttp::enabled(); },
                    [](bool on) { ProxyHttp::setEnabled(on); }, y, blocked);
        }

        std::string folderText() {
            std::u8string text = Downloads::folder().u8string();
            return std::string(text.begin(), text.end());
        }

        void downloadRows(float y, bool blocked) {
            Page::label("下载位置", y);
            auto folder = std::make_shared<TextBinding>(
                    "settings#folder", [] { return folderText(); },
                    [](const std::string& text) {
                        Config::data()["downloadFolder"] = text;
                        Config::save();
                    },
                    "音乐文件夹里的 B Music");
            folder->limit = 260;
            const std::string choose = "选择";
            float chooseW = Page::buttonWidth(choose, Icon::FOLDER_OPEN);
            if (Page::button("settings#chooseFolder", choose, Page::controlRight() - chooseW, y + Page::FIELD_Y,
                             chooseW, false, blocked, Icon::FOLDER_OPEN, FIELD_H)) {
                FileDialog::openFolder("选择下载位置", [](const std::vector<std::filesystem::path>& folders) {
                    std::u8string text = folders.front().u8string();
                    Config::data()["downloadFolder"] = std::string(text.begin(), text.end());
                    Config::save();
                });
            }
            TextFieldWidget field(folder);
            float fieldX = Page::controlRight() - chooseW - 8.0f - WIDE_FIELD;
            field.box(fieldX, y + Page::FIELD_Y, WIDE_FIELD, FIELD_H)
                    .radius(7.0f)
                    .bounds(fieldX, y + Page::FIELD_Y, WIDE_FIELD, FIELD_H)
                    .block(blocked);
            field.paint();
            y += Page::ROW_H;

            Page::label("打开下载文件夹", y);
            if (action("settings#openFolder", "打开", Icon::FOLDER_OPEN, y, blocked)) {
                Downloads::openFolder();
            }
            y += Page::ROW_H;

            Page::label("恢复默认位置", y);
            if (action("settings#resetFolder", "恢复", Icon::REFRESH, y, blocked)) {
                Config::data()["downloadFolder"] = std::string();
                Config::save();
            }
            y += Page::ROW_H;

            Page::label("下载音质", y);
            std::vector<std::pair<int, std::string>> options = {{-1, "跟随播放音质"}};
            for (const auto& option : qualities()) {
                options.push_back(option);
            }
            select("settings#downloadQuality",
                   ModeBinding::mapped<int>(
                           "settings#downloadQuality", [] { return Config::data().value("downloadQuality", -1); },
                           [](int value) {
                               Config::data()["downloadQuality"] = value;
                               Config::save();
                           },
                           std::move(options)),
                   y, blocked);
            y += Page::ROW_H;

            Page::label("音乐命名格式", y);
            select("settings#downloadNaming",
                   ModeBinding::mapped<Downloads::Naming>(
                           "settings#downloadNaming", [] { return Downloads::naming(); },
                           [](Downloads::Naming value) { Downloads::setNaming(value); },
                           {{Downloads::Naming::Title, "歌曲名"},
                            {Downloads::Naming::ArtistTitle, "歌手 - 歌曲名"},
                            {Downloads::Naming::TitleArtist, "歌曲名 - 歌手"}}),
                   y, blocked);
            y += Page::ROW_H;

            Page::label("文件分类", y);
            select("settings#downloadGrouping",
                   ModeBinding::mapped<Downloads::Grouping>(
                           "settings#downloadGrouping", [] { return Downloads::grouping(); },
                           [](Downloads::Grouping value) { Downloads::setGrouping(value); },
                           {{Downloads::Grouping::None, "关闭"},
                            {Downloads::Grouping::Artist, "按歌手分"},
                            {Downloads::Grouping::ArtistAlbum, "按歌手\\专辑分"}}),
                   y, blocked);
        }

        void lookRows(float y, bool blocked) {
            Page::label("主题", y);
            std::vector<std::pair<std::string, std::string>> themes;
            for (const Appearance::Theme& theme : Appearance::themes()) {
                themes.emplace_back(theme.key, theme.label);
            }
            select("settings#theme",
                   ModeBinding::mapped<std::string>(
                           "settings#theme", [] { return Appearance::theme().key; },
                           [](std::string key) { Appearance::setTheme(key); }, std::move(themes)),
                   y, blocked);
            y += Page::ROW_H;

            Page::label("主题色", y);
            auto accent = Bind::color(
                    "settings#accent", [] { return Appearance::accent(); },
                    [](uint32_t argb) { Appearance::setAccent(argb); });
            accent->resetTo(Appearance::defaultAccent());
            std::string picker = ThemeRuntime::accentPicker();
            accent->opaque = true;
            accent->hueOnly = picker == "hue";
            bool locked = picker == "none";
            float swatchX = Page::controlRight() - 15.0f;
            float savedAlpha = UiRender::alphaMul;
            if (locked) {
                UiRender::alphaMul = savedAlpha * 0.45f;
            }
            SwatchWidget swatch(accent);
            swatch.swatchAt(swatchX, y + Page::SWATCH_Y)
                    .picker(swatchX - 214.0f - 12.0f, y + (accent->hueOnly ? 7.0f : -120.0f))
                    .hoverRing()
                    .block(blocked || locked);
            swatch.paint();
            UiRender::alphaMul = savedAlpha;
            y += Page::ROW_H;

            Page::label("界面缩放", y);
            std::vector<std::pair<int, std::string>> zooms;
            for (int percent : Appearance::zooms()) {
                zooms.emplace_back(percent, std::to_string(percent) + "%");
            }
            select("settings#zoom",
                   ModeBinding::mapped<int>(
                           "settings#zoom", [] { return Appearance::zoom(); },
                           [](int percent) { Appearance::setZoom(percent); }, std::move(zooms)),
                   y, blocked);
            y += Page::ROW_H;

            Page::label("播放栏样式", y);
            select("settings#bar",
                   ModeBinding::mapped<bool>(
                           "settings#bar", [] { return PlayerBar::docked(); },
                           [](bool docked) { PlayerBar::setDocked(docked); },
                           {{true, "贴在底部"}, {false, "悬浮卡片"}}),
                   y, blocked);
            y += Page::ROW_H;

            Page::label("使用系统窗口边框", y);
            toggle(
                    "settings#systemFrame", [] { return Appearance::systemFrame(); },
                    [](bool on) { Appearance::setSystemFrame(on); }, y, blocked);
            y += Page::ROW_H;

            Page::label("记住窗口大小", y);
            toggle(
                    "settings#rememberWindow", [] { return Appearance::rememberWindow(); },
                    [](bool on) { Appearance::setRememberWindow(on); }, y, blocked);
        }

        void aboutRows(float y, bool blocked) {
            Page::label("名称", y);
            value(AppInfo::NAME, y);
            y += Page::ROW_H;

            Page::label("版本", y);
            value(AppInfo::VERSION, y);
            y += Page::ROW_H;

            Page::label("数据文件夹", y);
            if (action("settings#dataFolder", "打开", Icon::FOLDER_OPEN, y, blocked)) {
                Platform::open(Paths::dataDirectory());
            }
        }

        void drawSection(int section, bool covered) {
            switch (section) {
                case SECTION_LYRICS:
                    cardPage("settings#lyrics", DesktopLyrics::supported() ? 6 : 2, covered, lyricsRows);
                    break;
                case SECTION_DOWNLOADS: cardPage("settings#downloads", 6, covered, downloadRows); break;
                case SECTION_NETWORK: cardPage("settings#network", 1, covered, networkRows); break;
                case SECTION_LOOK: cardPage("settings#look", 6, covered, lookRows); break;
                case SECTION_ABOUT: cardPage("settings#about", 3, covered, aboutRows); break;
                default: cardPage("settings#playback", 5, covered, playbackRows); break;
            }
        }

        void rail(bool covered) {
            float y = Page::top();
            for (const Tab& tab : TABS) {
                NavItemWidget item("settings#tab#" + std::to_string(tab.section), Ui::glyph(tab.glyph), tab.label);
                item.selected(sections.page == tab.section).bounds(Page::left(), y, SIDE_W, NAV_ITEM_H).block(covered);
                item.paint();
                if (item.pressed) {
                    sections.go(tab.section);
                }
                y += NAV_STEP;
            }
        }
    }

    void draw() {
        bool covered = NewUi::overlayCoversMouse();
        rail(covered);
        sections.begin();
        Page::Column column(mainX());
        drawSection(sections.page, covered);
        sections.end();
    }
}
