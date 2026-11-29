#pragma once

#include "app/music/MusicSearch.h"

#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace Downloads {

    enum class State { Queued, Resolving, Running, Tagging, Done, Failed, Cancelled };

    struct Task {
        std::uint64_t id = 0;
        MusicSearch::Song song;
        State state = State::Queued;
        std::int64_t done = 0;
        std::int64_t total = 0;
        double speed = 0.0;
        int quality = 0;
        std::string path;
        std::string error;
        std::int64_t finished = 0;
    };

    constexpr size_t HISTORY = 120;

    enum class Naming { Title, ArtistTitle, TitleArtist };
    enum class Grouping { None, Artist, ArtistAlbum };

    Naming naming();
    void setNaming(Naming value);
    Grouping grouping();
    void setGrouping(Grouping value);

    const std::vector<Task>& tasks();
    void add(const MusicSearch::Song& song);
    void add(const std::vector<MusicSearch::Song>& songs);
    void cancel(std::uint64_t id);
    void retry(std::uint64_t id);
    void remove(std::uint64_t id);
    void clearFinished();
    bool downloaded(std::int64_t song);
    bool pending(std::int64_t song);
    std::string pathOf(std::int64_t song);
    const std::vector<float>& history();
    double speed();
    std::filesystem::path folder();
    void reveal(std::uint64_t id);
    void openFolder();
    void start();
    void poll();
    void stop();
}
