#include "ui/imgui/screens/player/PlayerBar.h"
#include "ui/imgui/screens/lyrics/DesktopLyrics.h"
#include "ui/imgui/panel/Icon.h"
#include "app/music/Account.h"
#include "app/music/Comments.h"
#include "app/music/Library.h"
#include "app/player/Player.h"
#include "app/system/Config.h"
#include "ui/imgui/screens/account/LoginDialog.h"
#include "ui/imgui/screens/music/MusicRows.h"
#include "ui/imgui/screens/player/QueuePanel.h"
#include "ui/imgui/screens/lyrics/LyricsPage.h"
#include "ui/imgui/screens/player/VolumePopup.h"
#include "ui/imgui/screens/shell/MainWindow.h"
#include "ui/imgui/screens/shell/Page.h"
#include "ui/imgui/screens/shell/SvgIcon.h"

#include "ui/imgui/menu/MenuItems.h"
#include "ui/imgui/panel/NewUi.h"
#include "ui/imgui/panel/UiCommon.h"
#include "ui/imgui/panel/UiCursor.h"
#include "ui/imgui/panel/UiFont.h"
#include "ui/imgui/panel/UiRender.h"
#include "ui/imgui/panel/UiSound.h"
#include "ui/imgui/panel/UiState.h"
#include "ui/imgui/panel/UiTheme.h"
#include "ui/imgui/panel/UiWidgets.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <unordered_map>

namespace PlayerBar {

    namespace {
        constexpr float PAD = 14.0f;
        constexpr float COVER = 44.0f;
        constexpr float COVER_RADIUS = 8.0f;
        constexpr float PLAY_SIZE = 18.0f;
        constexpr float STEP = 36.0f;
        constexpr float CONTROLS_HALF = STEP * 2.0f + 12.0f;
        constexpr float ZONE_GAP = 16.0f;
        constexpr float ICON_SIZE = 15.0f;
        constexpr float HIT = 24.0f;
        constexpr float VOLUME_W = 80.0f;
        constexpr float BLUR = 28.0f;
        constexpr float TINT_MIX = 0.42f;
        constexpr float DOCK_MIX = 0.3f;
        constexpr float HEART_BOX = 24.0f;
        constexpr float HEART_GAP = 18.0f;
        constexpr int GLASS_ALPHA = 158;
        constexpr float BAND = 3.0f;
        constexpr float BAND_HOVER = 5.0f;
        constexpr float BAND_HIT = 10.0f;
        constexpr float LINE = 2.0f;
        constexpr float LINE_HOVER = 4.0f;
        constexpr float CENTER_Y = (HEIGHT - BAND) * 0.5f;
        const char* const QUALITY_MENU = "player#quality";

        struct Drag {
            bool active = false;
            float value = 0.0f;
        };

        std::unordered_map<std::string, Drag> drags;

        uint32_t tinted(const MusicSearch::Song& song, uint32_t base, float amount, int alpha) {
            uint32_t cover = MusicRows::coverTint(song.cover, COVER);
            uint32_t target = cover != 0 ? UiRender::mix(base, cover, amount) : base;
            float red = UiState::motion("player#tint#r", (float) ((target >> 16) & 0xFF), 6.0f);
            float green = UiState::motion("player#tint#g", (float) ((target >> 8) & 0xFF), 6.0f);
            float blue = UiState::motion("player#tint#b", (float) (target & 0xFF), 6.0f);
            return UiRender::color(Ui::round(red), Ui::round(green), Ui::round(blue), alpha);
        }

        uint32_t glass(const MusicSearch::Song& song) {
            return tinted(song, UiTheme::panel(), TINT_MIX, GLASS_ALPHA);
        }

        SvgIcon::Shape modeShape(Player::Mode mode) {
            switch (mode) {
                case Player::Mode::Order: return SvgIcon::Shape::ListOrdered;
                case Player::Mode::Single: return SvgIcon::Shape::RepeatOne;
                case Player::Mode::Shuffle: return SvgIcon::Shape::Shuffle;
                default: return SvgIcon::Shape::Repeat;
            }
        }

        SvgIcon::Shape volumeShape(bool silent) {
            if (silent) {
                return SvgIcon::Shape::VolumeMute;
            }
            return Player::volume() < 0.5f ? SvgIcon::Shape::VolumeLow : SvgIcon::Shape::VolumeHigh;
        }

        float slider(const std::string& id, float x, float y, float w, float value, float marker, bool blocked,
                     bool& released) {
            released = false;
            Drag& drag = drags[id];
            bool hovered = !blocked && NewUi::hit(x - 6.0f, y - 9.0f, w + 12.0f, 18.0f);
            if (!blocked && NewUi::press(x - 6.0f, y - 9.0f, w + 12.0f, 18.0f)) {
                drag.active = true;
            }
            if (drag.active) {
                drag.value = std::clamp((NewUi::mouseX - x) / std::max(w, 1.0f), 0.0f, 1.0f);
                if (!NewUi::mouseDown) {
                    drag.active = false;
                    released = true;
                }
            }
            float shown = drag.active || released ? drag.value : std::clamp(value, 0.0f, 1.0f);
            float lit = UiState::motion(id + "#lit", hovered || drag.active ? 1.0f : 0.0f, 18.0f);
            float thickness = 3.0f + 2.0f * lit;
            float top = y - thickness * 0.5f;
            UiRender::roundRect(x, top, w, thickness, thickness * 0.5f, UiTheme::overlay(28));
            if (marker > 0.0f) {
                UiRender::roundRect(x, top, w * std::clamp(marker, 0.0f, 1.0f), thickness, thickness * 0.5f,
                                    UiTheme::overlay(46));
            }
            if (shown > 0.0f) {
                UiRender::roundRect(x, top, std::max(thickness, w * shown), thickness, thickness * 0.5f,
                                    UiTheme::textPrimary());
            }
            if (lit > 0.01f) {
                float saved = UiRender::alphaMul;
                UiRender::alphaMul = saved * lit;
                UiRender::circle(x + w * shown, y, 6.0f, UiTheme::textPrimary());
                UiRender::alphaMul = saved;
            }
            if (hovered || drag.active) {
                UiCursor::hand();
            }
            return shown;
        }

        void volumeControls(const std::string& id, float right, float cy, float sliderW, bool blocked) {
            float iconX = right - 12.0f;
            if (sliderW > 0.0f) {
                bool released = false;
                float level = Player::muted() ? 0.0f : Player::volume();
                float value = slider(id, right - sliderW, cy, sliderW, level, 0.0f, blocked, released);
                if (drags[id].active || released) {
                    Player::setVolume(value);
                    if (released) {
                        Player::remember();
                    }
                }
                iconX = right - sliderW - 20.0f;
            }
            bool silent = Player::muted() || Player::volume() <= 0.0f;
            int shape = (int) volumeShape(silent);
            if (MusicRows::shapeButton(id + "#mute", shape, Player::muted() ? "取消静音" : "静音", iconX, cy, ICON_SIZE,
                                       UiTheme::textMuted(), UiTheme::textPrimary(), blocked)) {
                Player::setMuted(!Player::muted());
            }
        }

        void qualityMenu(float right, float bottom) {
            MenuItems items;
            for (int i = 0; i < Player::QUALITY_COUNT; i++) {
                Player::Quality value = (Player::Quality) i;
                items.push_back(ActionMenuItem::make(Player::qualityName(value), 0, [value] {
                                    Player::setQuality(value);
                                })->checkedIf([value] { return Player::quality() == value; }));
            }
            NewUi::openMenuAbove(QUALITY_MENU, items, right, bottom, 150.0f);
        }

        void left(const MusicSearch::Song& song, float x, float cy, float limit, bool blocked) {
            MusicRows::cover(song.cover, x, cy - COVER * 0.5f, COVER, COVER_RADIUS, Icon::MUSIC);
            float textX = x + COVER + 12.0f;
            float room = std::max(0.0f, limit - textX);
            float trialW = 0.0f;
            if (Player::trial()) {
                trialW = UiFont::width("试听", UiFont::MEDIUM, UiWidgets::TEXT_SMALL) + 16.0f;
            }
            std::string title =
                    UiFont::fitEnd(song.name, UiFont::MEDIUM, UiWidgets::TEXT_BODY, std::max(0.0f, room - trialW));
            float titleW = UiFont::width(title, UiFont::MEDIUM, UiWidgets::TEXT_BODY);
            UiRender::textLine(title, textX, cy - 20.0f, 20.0f, UiTheme::textPrimary(), UiFont::MEDIUM,
                               UiWidgets::TEXT_BODY);
            if (trialW > 0.0f) {
                Page::tag("试听", textX + titleW + 6.0f, cy - 10.0f - Page::ROW_H * 0.5f, UiTheme::overlay(24),
                          UiTheme::textSecondary(), 5.0f);
            }
            std::string artists = UiFont::fitEnd(song.artists, UiFont::MEDIUM, UiWidgets::TEXT_SMALL, room);
            float artistsW = UiFont::width(artists, UiFont::MEDIUM, UiWidgets::TEXT_SMALL);
            bool linked = MusicRows::linked(song.artistIds);
            bool overArtists = linked && !blocked && NewUi::hit(textX, cy + 1.0f, artistsW, 18.0f);
            if (linked) {
                MusicRows::artistLinks("player#artists", song.artistNames, song.artistIds, textX, cy + 1.0f, 18.0f,
                                       room, UiWidgets::TEXT_SMALL, UiTheme::textMuted(), UiTheme::textPrimary(),
                                       blocked);
            } else {
                UiRender::textLine(artists, textX, cy + 1.0f, 18.0f, UiTheme::textMuted(), UiFont::MEDIUM,
                                   UiWidgets::TEXT_SMALL);
            }
            float textW = std::max(titleW + trialW, UiFont::width(artists, UiFont::MEDIUM, UiWidgets::TEXT_SMALL));
            float hitX = x;
            float hitY = cy - COVER * 0.5f;
            float hitW = COVER + 12.0f + std::min(room, textW);
            bool hovered = !blocked && !overArtists && NewUi::hit(hitX, hitY, hitW, COVER);
            float lit = UiState::motion("player#expand", hovered ? 1.0f : 0.0f, 16.0f);
            if (lit > 0.01f) {
                UiRender::roundRect(x, hitY, COVER, COVER, COVER_RADIUS,
                                    UiRender::color(0, 0, 0, Ui::round(110.0f * lit)));
                SvgIcon::draw(SvgIcon::Shape::ChevronUp, x + COVER * 0.5f, cy, 20.0f,
                              UiRender::color(255, 255, 255, Ui::round(255.0f * lit)));
            }
            if (hovered) {
                UiCursor::hand();
            }
            if (!blocked && !overArtists && NewUi::click(hitX, hitY, hitW, COVER)) {
                UiSound::request(UiSound::TICK);
                LyricsPage::open();
            }
        }

        void playButton(const std::string& scope, float cx, float cy, bool blocked, uint32_t rest, uint32_t hover) {
            bool playing = Player::state() == Player::State::Playing;
            if (Player::waiting()) {
                Page::spinner(cx, cy, 7.0f, rest);
                return;
            }
            if (MusicRows::morphButton(scope + "#play", playing, cx, cy, PLAY_SIZE, rest, hover, blocked)) {
                Player::toggle();
            }
        }

        void center(float cx, float cy, bool blocked) {
            controls("player", cx, cy, blocked, UiTheme::textSecondary(), UiTheme::textPrimary());
        }

        float volumeButton(float end, float cy, bool blocked) {
            float volumeX = end - HIT * 0.5f;
            VolumePopup::setAnchor(volumeX, cy - HIT * 0.5f - 4.0f);
            bool silent = Player::muted() || Player::volume() <= 0.0f;
            int shape = (int) volumeShape(silent);
            bool volumeOpen = VolumePopup::isOpen();
            if (MusicRows::shapeButton("player#volume", shape, "音量", volumeX, cy, ICON_SIZE,
                                       volumeOpen ? UiTheme::textPrimary() : UiTheme::textMuted(),
                                       UiTheme::textPrimary(), blocked)) {
                VolumePopup::toggle();
            }
            if (!blocked && NewUi::hit(volumeX - HIT * 0.5f, cy - HIT * 0.5f, HIT, HIT) && NewUi::wheel() != 0.0f) {
                float base = Player::muted() ? 0.0f : Player::volume();
                Player::setVolume(std::clamp(base + NewUi::wheel() * 0.05f, 0.0f, 1.0f));
                if (Player::muted()) {
                    Player::setMuted(false);
                }
                Player::remember();
            }
            return volumeX;
        }

        void idle(float x, float w, float y, float cy) {
            MusicRows::cover(std::string(), x + PAD + 6.0f, cy - COVER * 0.5f, COVER, COVER_RADIUS, Icon::MUSIC);
            float cx = x + w * 0.5f;
            uint32_t ink = UiTheme::textFaint();
            SvgIcon::draw(modeShape(Player::mode()), cx - STEP * 2.0f, cy, ICON_SIZE * 1.15f, ink);
            SvgIcon::draw(SvgIcon::Shape::Previous, cx - STEP, cy, ICON_SIZE * 1.15f, ink);
            SvgIcon::morph(1.0f, cx, cy, PLAY_SIZE * 1.15f, ink);
            SvgIcon::draw(SvgIcon::Shape::Next, cx + STEP, cy, ICON_SIZE * 1.15f, ink);
            SvgIcon::draw(SvgIcon::Shape::ListMusic, cx + STEP * 2.0f, cy, ICON_SIZE * 1.15f, ink);
            volumeButton(x + w - PAD - 6.0f, cy, false);
            UiRender::rect(x, y, w, LINE, UiTheme::overlay(22));
        }

        void right(const MusicSearch::Song& song, float start, float end, float cy, bool blocked) {
            float volumeX = volumeButton(end, cy, blocked);
            float qualityX = volumeX - HIT - 4.0f;
            std::string label = Player::level().empty() ? Player::qualityName(Player::quality()) : Player::level();
            bool menuOpen = NewUi::menuOwner == QUALITY_MENU;
            if (MusicRows::shapeButton("player#quality", (int) SvgIcon::Shape::Quality, "音质：" + label, qualityX, cy,
                                       ICON_SIZE, menuOpen ? UiTheme::textPrimary() : UiTheme::textMuted(),
                                       UiTheme::textPrimary(), blocked)) {
                qualityMenu(qualityX + HIT * 0.5f, cy - HIT * 0.5f - 4.0f);
            }
            float lyricsX = qualityX;
            if (DesktopLyrics::supported()) {
                lyricsX = qualityX - HIT - 4.0f;
                bool desktop = DesktopLyrics::enabled();
                if (MusicRows::shapeButton("player#desktopLyrics", (int) SvgIcon::Shape::Captions,
                                           desktop ? "关闭桌面歌词" : "打开桌面歌词", lyricsX, cy, ICON_SIZE,
                                           desktop ? UiTheme::textPrimary() : UiTheme::textMuted(),
                                           UiTheme::textPrimary(), blocked)) {
                    DesktopLyrics::setEnabled(!desktop);
                }
            }
            float commentX = lyricsX - HEART_BOX * 0.5f - HEART_GAP - ICON_SIZE * 1.15f * 0.5f;
            float heartX = commentX - HEART_BOX - HEART_GAP;
            if (song.id <= 0 || heartX - HIT * 0.5f < start) {
                return;
            }
            if (MusicRows::commentButton("player#comment", commentX, cy, HEART_BOX / 1.15f, blocked,
                                         Comments::countLabel(Comments::Kind::Song, song.id))) {
                MainWindow::showSong(song);
            }
            bool liked = Library::likes(song.id);
            if (MusicRows::heartButton("player#like", liked, heartX, cy, HEART_BOX / 1.15f, blocked, std::string(),
                                       Player::likes())) {
                if (!Account::signedIn()) {
                    LoginDialog::open();
                } else {
                    Library::like(song.id, !liked);
                }
            }
        }

        int dockState = -1;

        void line(float x, float y, float w, bool blocked) {
            const std::string id = "player#line";
            Drag& drag = drags[id];
            double duration = Player::duration();
            bool usable = duration > 0.0 && !blocked;
            bool hovered = usable && NewUi::hit(x, y - 3.0f, w, BAND_HIT);
            if (usable && NewUi::press(x, y - 3.0f, w, BAND_HIT)) {
                drag.active = true;
            }
            bool released = false;
            if (drag.active) {
                drag.value = std::clamp((NewUi::mouseX - x) / std::max(w, 1.0f), 0.0f, 1.0f);
                if (!NewUi::mouseDown) {
                    drag.active = false;
                    released = true;
                }
            }
            float played = drag.active || released
                    ? drag.value
                    : (duration > 0.0 ? std::clamp((float) (Player::position() / duration), 0.0f, 1.0f) : 0.0f);
            float lit = UiState::motion(id + "#lit", hovered || drag.active ? 1.0f : 0.0f, 18.0f);
            float thickness = LINE + (LINE_HOVER - LINE) * lit;
            UiRender::rect(x, y, w, thickness, UiTheme::overlay(22));
            float buffered = std::clamp(Player::buffered(), 0.0f, 1.0f);
            if (buffered > 0.0f) {
                UiRender::rect(x, y, w * buffered, thickness, UiTheme::overlay(40));
            }
            if (played > 0.0f) {
                UiRender::rect(x, y, w * played, thickness, UiTheme::textPrimary());
            }
            if (hovered || drag.active) {
                UiCursor::hand();
            }
            if (released) {
                Player::seek(drag.value * duration);
            }
        }

        void band(float x, float y, float w, bool blocked) {
            const std::string id = "player#band";
            Drag& drag = drags[id];
            float bottom = y + HEIGHT;
            double duration = Player::duration();
            bool usable = duration > 0.0 && !blocked;
            bool hovered = usable && NewUi::hit(x, bottom - BAND_HIT, w, BAND_HIT);
            if (usable && NewUi::press(x, bottom - BAND_HIT, w, BAND_HIT)) {
                drag.active = true;
            }
            bool released = false;
            if (drag.active) {
                drag.value = std::clamp((NewUi::mouseX - x) / std::max(w, 1.0f), 0.0f, 1.0f);
                if (!NewUi::mouseDown) {
                    drag.active = false;
                    released = true;
                }
            }
            float played = drag.active || released
                    ? drag.value
                    : (duration > 0.0 ? std::clamp((float) (Player::position() / duration), 0.0f, 1.0f) : 0.0f);
            float lit = UiState::motion(id + "#lit", hovered || drag.active ? 1.0f : 0.0f, 18.0f);
            float thickness = BAND + (BAND_HOVER - BAND) * lit;
            float bandTop = bottom - thickness;
            auto fill = [&](float to, uint32_t color) {
                if (to <= 0.0f) {
                    return;
                }
                UiRender::scissor(x, bandTop, w * std::min(to, 1.0f), thickness);
                UiRender::roundRect(x, y, w, HEIGHT, Page::CARD_RADIUS, color);
                UiRender::unscissor();
            };
            fill(1.0f, UiTheme::overlay(26));
            fill(Player::buffered(), UiTheme::overlay(44));
            fill(played, UiTheme::textPrimary());
            if (hovered || drag.active) {
                UiCursor::hand();
            }
            if (released) {
                Player::seek(drag.value * duration);
            }
        }
    }

    std::string clock(double seconds) {
        if (!(seconds > 0.0)) {
            return "00:00";
        }
        long long total = (long long) std::floor(seconds);
        char out[16];
        std::snprintf(out, sizeof(out), "%02lld:%02lld", total / 60, total % 60);
        return out;
    }

    bool track(const std::string& id, float x, float y, float w, double position, double duration, float buffered,
               double& target, bool blocked) {
        bool released = false;
        float fraction = duration > 0.0 ? (float) (position / duration) : 0.0f;
        float shown = slider(id, x, y, w, fraction, buffered, blocked || duration <= 0.0, released);
        double now = drags[id].active || released ? shown * duration : position;
        std::string elapsed = clock(now);
        std::string total = clock(duration);
        float elapsedW = UiFont::width(elapsed, UiFont::MEDIUM, UiWidgets::TEXT_CAPTION);
        UiRender::textLine(elapsed, x - 12.0f - elapsedW, y - 9.0f, 18.0f, UiTheme::textFaint(), UiFont::MEDIUM,
                           UiWidgets::TEXT_CAPTION);
        UiRender::textLine(total, x + w + 12.0f, y - 9.0f, 18.0f, UiTheme::textFaint(), UiFont::MEDIUM,
                           UiWidgets::TEXT_CAPTION);
        if (released) {
            target = (double) shown * duration;
            return true;
        }
        return false;
    }

    void volume(const std::string& id, float right, float centerY, bool blocked) {
        volumeControls(id, right, centerY, VOLUME_W, blocked);
    }

    void controls(const std::string& scope, float cx, float cy, bool blocked, uint32_t rest, uint32_t hover) {
        Player::Mode mode = Player::mode();
        if (MusicRows::shapeButton(scope + "#mode", (int) modeShape(mode), Player::modeName(mode), cx - STEP * 2.0f, cy,
                                   ICON_SIZE, rest, hover, blocked)) {
            Player::setMode((Player::Mode) (((int) mode + 1) % Player::MODE_COUNT));
        }
        if (MusicRows::shapeButton(scope + "#previous", (int) SvgIcon::Shape::Previous, "上一首", cx - STEP, cy,
                                   ICON_SIZE, rest, hover, blocked)) {
            Player::previous();
        }
        playButton(scope, cx, cy, blocked, rest, hover);
        if (MusicRows::shapeButton(scope + "#next", (int) SvgIcon::Shape::Next, "下一首", cx + STEP, cy, ICON_SIZE,
                                   rest, hover, blocked)) {
            Player::next();
        }
        bool queueOpen = QueuePanel::isOpen();
        if (MusicRows::shapeButton(scope + "#queue", (int) SvgIcon::Shape::ListMusic, "播放列表", cx + STEP * 2.0f, cy,
                                   ICON_SIZE, queueOpen ? hover : rest, hover, blocked)) {
            QueuePanel::toggle();
        }
    }

    bool visible() {
        return Player::current() != nullptr;
    }

    bool docked() {
        if (dockState < 0) {
            dockState = Config::data().value("playerBarMode", std::string("docked")) == "floating" ? 0 : 1;
        }
        return dockState == 1;
    }

    void setDocked(bool value) {
        dockState = value ? 1 : 0;
        Config::data()["playerBarMode"] = value ? "docked" : "floating";
        Config::save();
    }

    float reserved() {
        return docked() ? 0.0f : HEIGHT + MARGIN * 2.0f;
    }

    float top() {
        return docked() ? MainWindow::height() - DOCK_HEIGHT : MainWindow::height() - MARGIN - HEIGHT;
    }

    void shield(bool active) {
        if (!active || !visible() || docked()) {
            Page::occlude(0.0f, 0.0f, 0.0f, 0.0f);
            return;
        }
        MainWindow::Rect panel = MainWindow::panel();
        Page::occlude(panel.x + MARGIN, top(), panel.w - MARGIN * 2.0f, HEIGHT);
    }

    void draw() {
        const MusicSearch::Song* song = Player::current();
        bool blocked = false;
        if (docked()) {
            float x = 0.0f;
            float w = MainWindow::width();
            float y = top();
            float cy = y + DOCK_HEIGHT * 0.5f + 1.0f;
            if (song == nullptr) {
                idle(x, w, y, cy);
                return;
            }
            UiRender::roundRect(x, y, w, DOCK_HEIGHT, MainWindow::cornerRadius + 1.0f,
                                tinted(*song, UiTheme::sidebar(), DOCK_MIX, 255), 0xC);
            float cx = x + w * 0.5f;
            left(*song, x + PAD + 6.0f, cy, cx - CONTROLS_HALF - ZONE_GAP, blocked);
            center(cx, cy, blocked);
            right(*song, cx + CONTROLS_HALF + ZONE_GAP, x + w - PAD - 6.0f, cy, blocked);
            line(x, y, w, blocked);
            return;
        }
        if (song == nullptr) {
            return;
        }
        MainWindow::Rect panel = MainWindow::panel();
        float x = panel.x + MARGIN;
        float w = panel.w - MARGIN * 2.0f;
        float y = top();
        UiRender::blur(x, y, w, HEIGHT, Page::CARD_RADIUS, BLUR, true);
        UiRender::shadow(x, y, w, HEIGHT, Page::CARD_RADIUS, 18.0f, 6.0f, UiRender::color(0, 0, 0, 55));
        UiRender::roundRect(x, y, w, HEIGHT, Page::CARD_RADIUS, glass(*song));
        float cx = x + w * 0.5f;
        float cy = y + CENTER_Y;
        left(*song, x + PAD, cy, cx - CONTROLS_HALF - ZONE_GAP, blocked);
        center(cx, cy, blocked);
        right(*song, cx + CONTROLS_HALF + ZONE_GAP, x + w - PAD, cy, blocked);
        band(x, y, w, blocked);
    }

}
