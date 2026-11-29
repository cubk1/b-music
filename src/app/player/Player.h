#pragma once

#include "app/music/MusicSearch.h"

#include <cstddef>
#include <string>
#include <vector>

namespace Player {

    enum class State { Idle, Loading, Playing, Paused };
    enum class Mode { Order, Loop, Single, Shuffle };
    enum class Quality { Standard, Higher, Exhigh, Lossless, Hires, Jyeffect, Sky, Jymaster };

    constexpr int MODE_COUNT = 4;
    constexpr int QUALITY_COUNT = 8;

    void start();
    void poll();
    void stop();

    void play(const std::vector<MusicSearch::Song>& songs, size_t index);
    void jump(size_t index);
    void playNext(const std::vector<MusicSearch::Song>& songs);
    void playNow(const MusicSearch::Song& song);
    void remove(size_t index);
    void clear();
    void toggle();
    void pause();
    void resume();
    void next();
    void previous();
    void seek(double seconds);
    void suspend();
    void reclaim();

    State state();
    bool waiting();
    const MusicSearch::Song* current();
    const std::vector<MusicSearch::Song>& queue();
    size_t index();
    double position();
    double duration();
    float buffered();

    float volume();
    void setVolume(float value);
    bool muted();
    void setMuted(bool value);
    bool fade();
    void setFade(bool value);
    bool volumeBalance();
    void setVolumeBalance(bool value);
    std::vector<std::string> outputDevices();
    const std::string& outputDevice();
    void setOutputDevice(const std::string& name);
    void remember();

    Mode mode();
    void setMode(Mode value);
    const char* modeName(Mode value);

    Quality quality();
    void setQuality(Quality value);
    const char* qualityName(Quality value);
    const std::string& level();
    bool trial();
    const std::string& likes();
}
