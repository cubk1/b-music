#include "ui/imgui/screens/player/VolumePopup.h"
#include "ui/imgui/panel/Icon.h"
#include "app/player/Player.h"
#include "ui/imgui/screens/music/MusicRows.h"
#include "ui/imgui/screens/shell/SvgIcon.h"
#include "ui/imgui/screens/shell/Page.h"

#include "ui/imgui/overlay/UiOverlays.h"
#include "ui/imgui/panel/NewUi.h"
#include "ui/imgui/panel/UiCommon.h"
#include "ui/imgui/panel/UiCursor.h"
#include "ui/imgui/panel/UiFont.h"
#include "ui/imgui/panel/UiRender.h"
#include "ui/imgui/panel/UiState.h"
#include "ui/imgui/panel/UiTheme.h"
#include "ui/imgui/panel/UiWidgets.h"

#include "imgui.h"

#include <algorithm>
#include <cmath>
#include <string>

namespace VolumePopup {

    namespace {
        constexpr float WIDTH = 44.0f;
        constexpr float HEIGHT = 168.0f;
        constexpr float TRACK_TOP = 34.0f;
        constexpr float TRACK_BOTTOM = 46.0f;
        constexpr float TRACK_W = 4.0f;
        constexpr float WHEEL_STEP = 0.05f;
        constexpr double REOPEN_DELAY = 0.5;
        constexpr float ICON_PICK = 14.0f;

        bool opened = false;
        bool registered = false;
        bool dragging = false;
        float anchorX = 0.0f;
        float anchorBottom = 0.0f;
        float slideOffset = 0.0f;
        double closedAt = -10.0;

        float left() {
            return anchorX - WIDTH * 0.5f;
        }

        float top() {
            return anchorBottom - HEIGHT + slideOffset;
        }

        void releasePopup() {
            opened = false;
            dragging = false;
            closedAt = ImGui::GetTime();
        }

        void nudge(float amount) {
            float base = Player::muted() ? 0.0f : Player::volume();
            Player::setVolume(std::clamp(base + amount, 0.0f, 1.0f));
            if (Player::muted()) {
                Player::setMuted(false);
            }
            Player::remember();
        }

        void paint();

        class Layer final : public Overlay {
        public:
            bool isOpen() override {
                return opened;
            }

            void release() override {
                releasePopup();
            }

            void draw() override {
                paint();
            }

            bool scroll(double amount) override {
                float mx = NewUi::mouseX;
                float my = NewUi::mouseY;
                bool overIcon =
                        std::fabs(mx - anchorX) <= ICON_PICK && my >= anchorBottom && my <= anchorBottom + 40.0f;
                if (!contains(mx, my) && !overIcon) {
                    return false;
                }
                nudge((float) amount * WHEEL_STEP);
                return true;
            }

            bool bounded() override {
                return true;
            }

            bool contains(float x, float y) override {
                float rectX = left();
                float rectY = top();
                return x >= rectX && x <= rectX + WIDTH && y >= rectY && y <= rectY + HEIGHT;
            }
        };

        Layer layer;

        void paint() {
            float open = UiState::motionFrom("volume#open", opened ? 1.0f : 0.0f, 16.0f, 0.0f);
            if (open < 0.002f) {
                return;
            }
            float eased = 1.0f - (float) std::pow(1.0f - open, 3.0);
            slideOffset = (1.0f - eased) * 8.0f;
            float rectX = left();
            float rectY = top();
            float saved = UiRender::alphaMul;
            UiRender::alphaMul = saved * open;
            UiRender::shadow(rectX, rectY, WIDTH, HEIGHT, Page::CARD_RADIUS, 16.0f, 4.0f, UiRender::color(0, 0, 0, 80));
            Page::card(rectX, rectY, WIDTH, HEIGHT);
            NewUi::markOverlayUnion(rectX, rectY, WIDTH, HEIGHT);
            float cx = rectX + WIDTH * 0.5f;
            float trackTop = rectY + TRACK_TOP;
            float trackH = HEIGHT - TRACK_TOP - TRACK_BOTTOM;
            float pickX = rectX;
            float pickY = trackTop - 8.0f;
            float pickH = trackH + 16.0f;
            if (opened && NewUi::press(pickX, pickY, WIDTH, pickH)) {
                dragging = true;
            }
            float value = Player::muted() ? 0.0f : Player::volume();
            if (dragging) {
                value = std::clamp((trackTop + trackH - NewUi::mouseY) / trackH, 0.0f, 1.0f);
                Player::setVolume(value);
                if (Player::muted()) {
                    Player::setMuted(false);
                }
                if (!NewUi::mouseDown) {
                    dragging = false;
                    Player::remember();
                }
            }
            std::string percent = std::to_string((int) std::lround(value * 100.0f));
            float percentW = UiFont::width(percent, UiFont::MEDIUM, UiWidgets::TEXT_CAPTION);
            UiRender::textLine(percent, cx - percentW * 0.5f, rectY + 8.0f, 18.0f, UiTheme::textMuted(), UiFont::MEDIUM,
                               UiWidgets::TEXT_CAPTION);
            float trackX = cx - TRACK_W * 0.5f;
            UiRender::roundRect(trackX, trackTop, TRACK_W, trackH, TRACK_W * 0.5f, UiTheme::overlay(30));
            float filled = trackH * value;
            if (filled > 0.0f) {
                UiRender::roundRect(trackX, trackTop + trackH - filled, TRACK_W, filled, TRACK_W * 0.5f,
                                    UiTheme::textPrimary());
            }
            bool hovered = NewUi::hit(pickX, pickY, WIDTH, pickH);
            if (hovered || dragging) {
                UiCursor::hand();
            }
            bool silent = Player::muted() || Player::volume() <= 0.0f;
            int shape = (int) (silent ? SvgIcon::Shape::VolumeMute : SvgIcon::Shape::VolumeHigh);
            if (MusicRows::shapeButton("volume#mute", shape, silent ? "取消静音" : "静音", cx, rectY + HEIGHT - 22.0f,
                                       14.0f, UiTheme::textMuted(), UiTheme::textPrimary(), false)) {
                Player::setMuted(!Player::muted());
            }
            UiRender::alphaMul = saved;
        }
    }

    void setAnchor(float centerX, float bottom) {
        anchorX = centerX;
        anchorBottom = bottom;
    }

    void toggle() {
        if (opened) {
            close();
            return;
        }
        if (ImGui::GetTime() - closedAt < REOPEN_DELAY) {
            return;
        }
        if (!registered) {
            registered = true;
            UiOverlays::addLayerBefore(&layer, UiOverlays::sub);
        }
        UiOverlays::openOn(nullptr, &layer);
        opened = true;
    }

    void close() {
        if (!opened) {
            return;
        }
        UiOverlays::close(&layer);
        releasePopup();
    }

    bool isOpen() {
        return opened;
    }
}
