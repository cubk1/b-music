#include "app/player/Player.h"
#include "app/music/MusicApi.h"
#include "app/player/AudioOutput.h"
#include "app/player/HttpStream.h"
#include "app/player/MediaSession.h"
#include "app/music/Account.h"
#include "app/music/SongJson.h"
#include "app/system/Config.h"
#include "app/system/Store.h"
#include "app/system/Notices.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <filesystem>
#include <optional>
#include <memory>
#include <numeric>
#include <random>
#include <string_view>

namespace Player {

    namespace {
        using b_music_base_ncm::AudioLevel;
        using b_music_base_ncm::PlayUrlInfo;
        using b_music_base_ncm::SongRedCount;

        const char* const QUALITY_NAMES[QUALITY_COUNT] = {"标准",   "较高",     "极高",       "无损",
                                                          "Hi-Res", "高清臻音", "沉浸环绕声", "超清母带"};
        const char* const LEVEL_KEYS[QUALITY_COUNT] = {"standard", "higher",   "exhigh", "lossless",
                                                       "hires",    "jyeffect", "sky",    "jymaster"};
        const char* const MODE_NAMES[MODE_COUNT] = {"顺序播放", "列表循环", "单曲循环", "随机播放"};

        std::vector<MusicSearch::Song> list;
        std::vector<size_t> shuffled;
        size_t at = 0;
        std::shared_ptr<MediaSession> session;
        State status = State::Idle;
        int ticket = 0;
        float volumeLevel = 0.8f;
        bool mute = false;
        bool fadeEnabled = false;
        bool balanceEnabled = false;
        std::string outputName;
        Mode playMode = Mode::Loop;
        Quality preferred = Quality::Exhigh;
        std::string delivered;
        bool trialClip = false;
        std::string likeLabel;
        int failures = 0;
        bool confirming = false;
        bool suspended = false;
        bool autoplay = true;
        double pendingSeek = -1.0;
        double resumeAt = 0.0;
        std::int64_t heardId = 0;
        bool heardLocal = false;
        double heard = 0.0;
        double heardAt = 0.0;
        bool announced = false;
        constexpr double REPORT_SECONDS = 30.0;
        constexpr double FINISH_SECONDS = 10.0;
        std::chrono::steady_clock::time_point lastSaved = std::chrono::steady_clock::now();
        constexpr const char* QUEUE_STORE = "Queue";
        constexpr size_t QUEUE_LIMIT = 2000;
        constexpr double SAVE_SECONDS = 15.0;

        double currentPosition() {
            if (session) {
                return session->position();
            }
            if (pendingSeek > 0.0) {
                return pendingSeek;
            }
            return resumeAt;
        }

        void saveQueue() {
            lastSaved = std::chrono::steady_clock::now();
            if (list.empty()) {
                Store::remove(QUEUE_STORE);
                return;
            }
            size_t from = 0;
            size_t to = list.size();
            if (list.size() > QUEUE_LIMIT) {
                from = at > QUEUE_LIMIT / 2 ? std::min(at - QUEUE_LIMIT / 2, list.size() - QUEUE_LIMIT) : 0;
                to = from + QUEUE_LIMIT;
            }
            nlohmann::json songs = nlohmann::json::array();
            for (size_t i = from; i < to; i++) {
                songs.push_back(SongJson::write(list[i]));
            }
            nlohmann::json doc = {{"songs", songs}, {"index", at - from}, {"position", currentPosition()}};
            Store::save(QUEUE_STORE, doc.dump(), true);
        }

        void reshuffle();

        void restoreQueue() {
            std::optional<std::string> stored = Store::load(QUEUE_STORE);
            if (!stored) {
                return;
            }
            nlohmann::json doc = nlohmann::json::parse(*stored, nullptr, false);
            if (!doc.is_object() || !doc.contains("songs") || !doc["songs"].is_array()) {
                return;
            }
            list.clear();
            for (const nlohmann::json& item : doc["songs"]) {
                MusicSearch::Song song = SongJson::read(item);
                if (song.id > 0) {
                    list.push_back(std::move(song));
                }
            }
            if (list.empty()) {
                return;
            }
            at = std::min(doc.value("index", (size_t) 0), list.size() - 1);
            resumeAt = std::max(0.0, doc.value("position", 0.0));
            status = State::Paused;
            reshuffle();
        }

        void applyVolume() {
            AudioOutput::setVolume(mute ? 0.0f : volumeLevel * volumeLevel);
        }

        void release() {
            if (!session) {
                return;
            }
            AudioOutput::detach(session.get());
            MediaSession::retire(std::move(session));
            session.reset();
        }

        void reshuffle() {
            shuffled.resize(list.size());
            std::iota(shuffled.begin(), shuffled.end(), (size_t) 0);
            if (shuffled.empty()) {
                return;
            }
            static std::mt19937 random{std::random_device{}()};
            std::shuffle(shuffled.begin(), shuffled.end(), random);
            auto found = std::find(shuffled.begin(), shuffled.end(), at);
            if (found != shuffled.end()) {
                std::iter_swap(shuffled.begin(), found);
            }
        }

        std::string levelName(const std::string& key) {
            for (int i = 0; i < QUALITY_COUNT; i++) {
                if (key == LEVEL_KEYS[i]) {
                    return QUALITY_NAMES[i];
                }
            }
            return std::string();
        }

        void report(const char* end) {
            std::int64_t id = heardId;
            int seconds = (int) std::lround(heard);
            bool local = heardLocal;
            heard = 0.0;
            double least = std::string_view(end) == "playend" ? FINISH_SECONDS : REPORT_SECONDS;
            if (id <= 0 || seconds < (int) least || !Account::signedIn()) {
                return;
            }
            std::string reason = end;
            MusicApi::request<bool>(
                    [id, seconds, reason, local](MusicApi::Client& client) {
                        return client.notify_music_play_done(id, seconds, reason, local, 0);
                    },
                    [](MusicApi::Result<bool>) {});
        }

        void announce() {
            if (announced || heardId <= 0 || status != State::Playing || !Account::signedIn()) {
                return;
            }
            announced = true;
            std::int64_t id = heardId;
            MusicApi::request<bool>([id](MusicApi::Client& client) { return client.notify_music_play_start(id, 0); },
                                    [](MusicApi::Result<bool>) {});
        }

        void listen() {
            if (!session) {
                return;
            }
            announce();
            double now = session->position();
            double step = now - heardAt;
            if (status == State::Playing && step > 0.0 && step < 5.0) {
                heard += step;
            }
            heardAt = now;
        }

        void load(size_t index, double startAt, bool play);

        void advance(int step) {
            if (list.empty()) {
                return;
            }
            size_t count = list.size();
            size_t target = 0;
            if (playMode == Mode::Shuffle && shuffled.size() == count) {
                size_t place = (size_t) (std::find(shuffled.begin(), shuffled.end(), at) - shuffled.begin());
                place = place >= count ? 0 : place;
                target = shuffled[(place + count + (size_t) (step % (int) count + (int) count)) % count];
            } else {
                target = (at + count + (size_t) (step % (int) count + (int) count)) % count;
            }
            load(target, 0.0, true);
        }

        void skip(const std::string& message) {
            Notices::add(Notices::Kind::Failed, message, 3000);
            release();
            failures++;
            if (failures >= (int) list.size()) {
                failures = 0;
                status = State::Paused;
                return;
            }
            advance(1);
        }

        void countLikes(int serial, std::int64_t id) {
            if (id <= 0) {
                return;
            }
            MusicApi::request<SongRedCount>([id](MusicApi::Client& client) { return client.get_song_red_count(id); },
                                            [serial](MusicApi::Result<SongRedCount> result) {
                                                if (serial != ticket || !result || result->count <= 0) {
                                                    return;
                                                }
                                                likeLabel = result->count_desc.empty() ? std::to_string(result->count)
                                                                                       : result->count_desc;
                                            });
        }

        void openLocal(const std::string& path, double startAt) {
            std::error_code error;
            if (!std::filesystem::exists(std::filesystem::path(std::u8string(path.begin(), path.end())), error)) {
                skip("找不到这首歌的本地文件");
                return;
            }
            if (!AudioOutput::open()) {
                status = State::Paused;
                Notices::add(Notices::Kind::Failed, "无法打开音频设备", 3000);
                return;
            }
            session = std::make_shared<MediaSession>(MediaSession::local(path), 0, AudioOutput::sampleRate(), false,
                                                     startAt);
            bool running = autoplay && !suspended;
            session->setPaused(!running);
            if (!suspended) {
                AudioOutput::attach(session);
            }
            status = running ? State::Playing : State::Paused;
            delivered = "本地文件";
        }

        void load(size_t index, double startAt, bool play) {
            listen();
            report("ui");
            release();
            if (index >= list.size()) {
                status = State::Idle;
                return;
            }
            at = index;
            resumeAt = 0.0;
            heardId = list[at].id;
            heardLocal = !list[at].file.empty();
            heard = 0.0;
            heardAt = startAt;
            announced = false;
            int serial = ++ticket;
            status = State::Loading;
            delivered.clear();
            trialClip = false;
            likeLabel.clear();
            autoplay = play;
            pendingSeek = -1.0;
            confirming = true;
            std::int64_t id = list[at].id;
            if (!list[at].file.empty()) {
                openLocal(list[at].file, startAt);
                countLikes(serial, id);
                saveQueue();
                return;
            }
            Quality quality = preferred;
            MusicApi::request<std::vector<PlayUrlInfo>>(
                    [id, quality](MusicApi::Client& client) {
                        std::int64_t ids[] = {id};
                        return client.get_songs_play_url(ids, (AudioLevel) quality,
                                                         quality <= Quality::Exhigh ? "mp3" : "flac");
                    },
                    [serial, startAt](MusicApi::Result<std::vector<PlayUrlInfo>> result) {
                        if (serial != ticket) {
                            return;
                        }
                        if (!result || result->empty() || result->front().url.empty()) {
                            skip("这首歌暂时无法播放");
                            return;
                        }
                        if (!AudioOutput::open()) {
                            status = State::Paused;
                            Notices::add(Notices::Kind::Failed, "无法打开音频设备", 3000);
                            return;
                        }
                        const PlayUrlInfo& info = result->front();
                        double begin = pendingSeek >= 0.0 ? pendingSeek : startAt;
                        session = std::make_shared<MediaSession>(info.url, info.size, AudioOutput::sampleRate(), false,
                                                                 begin);
                        bool running = autoplay && !suspended;
                        session->setPaused(!running);
                        if (!suspended) {
                            AudioOutput::attach(session);
                        }
                        status = running ? State::Playing : State::Paused;
                        delivered = levelName(info.level);
                        trialClip = info.free_trial;
                        if (trialClip) {
                            Notices::add(Notices::Kind::Info, "这首歌目前只能试听片段", 3000);
                        }
                    });
            countLikes(serial, id);
            saveQueue();
        }

        void persist() {
            nlohmann::json& data = Config::data();
            data["volume"] = volumeLevel;
            data["muted"] = mute;
            data["fade"] = fadeEnabled;
            data["volumeBalance"] = balanceEnabled;
            data["outputDevice"] = outputName;
            data["playMode"] = (int) playMode;
            data["quality"] = (int) preferred;
            Config::save();
        }

        void finished() {
            listen();
            report("playend");
            heardAt = 0.0;
            switch (playMode) {
                case Mode::Single: session->seek(0.0); break;
                case Mode::Order:
                    if (at + 1 >= list.size()) {
                        session->seek(0.0);
                        session->setPaused(true);
                        status = State::Paused;
                    } else {
                        advance(1);
                    }
                    break;
                default: advance(1); break;
            }
        }
    }

    void start() {
        const nlohmann::json& data = Config::data();
        volumeLevel = std::clamp(data.value("volume", 0.8f), 0.0f, 1.0f);
        mute = data.value("muted", false);
        fadeEnabled = data.value("fade", false);
        balanceEnabled = data.value("volumeBalance", false);
        outputName = data.value("outputDevice", std::string());
        playMode = (Mode) std::clamp(data.value("playMode", (int) Mode::Loop), 0, MODE_COUNT - 1);
        preferred = (Quality) std::clamp(data.value("quality", (int) Quality::Exhigh), 0, QUALITY_COUNT - 1);
        HttpStream::purge();
        AudioOutput::setFade(fadeEnabled);
        AudioOutput::setBalance(balanceEnabled);
        AudioOutput::setDevice(outputName);
        applyVolume();
        restoreQueue();
    }

    void poll() {
        MediaSession::reap(false);
        if (!session) {
            return;
        }
        if (confirming && session->opened()) {
            confirming = false;
            failures = 0;
        }
        if (session->failed()) {
            skip("这首歌播放失败");
            return;
        }
        listen();
        if (status == State::Playing && session->ended()) {
            finished();
        }
        if (status == State::Playing &&
            std::chrono::duration<double>(std::chrono::steady_clock::now() - lastSaved).count() >= SAVE_SECONDS) {
            saveQueue();
        }
    }

    void stop() {
        listen();
        report("ui");
        saveQueue();
        ++ticket;
        release();
        MediaSession::reap(true);
        AudioOutput::close();
        status = State::Idle;
    }

    void play(const std::vector<MusicSearch::Song>& songs, size_t index) {
        if (songs.empty() || index >= songs.size()) {
            return;
        }
        list = songs;
        at = index;
        failures = 0;
        reshuffle();
        load(index, 0.0, true);
    }

    void jump(size_t index) {
        if (index < list.size()) {
            load(index, 0.0, true);
        }
    }

    void playNext(const std::vector<MusicSearch::Song>& songs) {
        if (songs.empty()) {
            return;
        }
        if (list.empty()) {
            play(songs, 0);
            return;
        }
        size_t where = std::min(at + 1, list.size());
        list.insert(list.begin() + (std::ptrdiff_t) where, songs.begin(), songs.end());
        reshuffle();
        saveQueue();
    }

    void playNow(const MusicSearch::Song& song) {
        if (list.empty()) {
            play({song}, 0);
            return;
        }
        for (size_t i = 0; i < list.size(); i++) {
            bool same = song.id > 0 ? list[i].id == song.id && list[i].file == song.file
                                    : !song.file.empty() && list[i].file == song.file;
            if (same) {
                jump(i);
                return;
            }
        }
        list.insert(list.begin() + (std::ptrdiff_t) (at + 1), song);
        reshuffle();
        jump(at + 1);
    }

    void remove(size_t index) {
        if (index >= list.size()) {
            return;
        }
        if (list.size() == 1) {
            clear();
            return;
        }
        list.erase(list.begin() + (std::ptrdiff_t) index);
        if (index < at) {
            at--;
            reshuffle();
            saveQueue();
            return;
        }
        if (index == at) {
            at = std::min(at, list.size() - 1);
            reshuffle();
            load(at, 0.0, status == State::Playing || status == State::Loading);
            return;
        }
        reshuffle();
        saveQueue();
    }

    void clear() {
        listen();
        report("ui");
        ++ticket;
        release();
        list.clear();
        shuffled.clear();
        at = 0;
        resumeAt = 0.0;
        status = State::Idle;
        saveQueue();
    }

    void toggle() {
        if (status == State::Playing || (status == State::Loading && autoplay)) {
            pause();
        } else {
            resume();
        }
    }

    void pause() {
        if (status == State::Loading) {
            autoplay = false;
        }
        if (session) {
            session->setPaused(true);
        }
        if (status == State::Playing) {
            status = State::Paused;
        }
        saveQueue();
    }

    void resume() {
        if (suspended || list.empty()) {
            return;
        }
        if (status == State::Loading) {
            autoplay = true;
            return;
        }
        if (!session) {
            double from = resumeAt;
            load(at, from, true);
            return;
        }
        if (session->ended()) {
            session->seek(0.0);
        }
        AudioOutput::attach(session);
        session->setPaused(false);
        status = State::Playing;
    }

    void next() {
        advance(1);
    }

    void previous() {
        if (session && position() > 3.0) {
            seek(0.0);
            return;
        }
        advance(-1);
    }

    void seek(double seconds) {
        if (session) {
            session->seek(std::max(0.0, seconds));
        } else if (status == State::Loading) {
            pendingSeek = std::max(0.0, seconds);
        } else if (!list.empty()) {
            resumeAt = std::max(0.0, seconds);
        }
    }

    void suspend() {
        suspended = true;
        if (status == State::Loading) {
            autoplay = false;
        }
        if (session) {
            session->setPaused(true);
            AudioOutput::detach(session.get());
        }
        if (status == State::Playing) {
            status = State::Paused;
        }
    }

    void reclaim() {
        suspended = false;
        if (session) {
            AudioOutput::attach(session);
        }
    }

    State state() {
        return status;
    }

    bool waiting() {
        return status == State::Loading || (status == State::Playing && session && session->buffering());
    }

    const MusicSearch::Song* current() {
        return at < list.size() ? &list[at] : nullptr;
    }

    const std::vector<MusicSearch::Song>& queue() {
        return list;
    }

    size_t index() {
        return at;
    }

    double position() {
        return currentPosition();
    }

    double duration() {
        if (session && session->duration() > 0.0) {
            return session->duration();
        }
        const MusicSearch::Song* song = current();
        return song != nullptr ? (double) song->durationMs / 1000.0 : 0.0;
    }

    float buffered() {
        return session ? session->buffered() : 0.0f;
    }

    float volume() {
        return volumeLevel;
    }

    void setVolume(float value) {
        volumeLevel = std::clamp(value, 0.0f, 1.0f);
        if (volumeLevel > 0.0f) {
            mute = false;
        }
        applyVolume();
    }

    bool muted() {
        return mute;
    }

    void setMuted(bool value) {
        mute = value;
        applyVolume();
        persist();
    }

    bool fade() {
        return fadeEnabled;
    }

    void setFade(bool value) {
        fadeEnabled = value;
        AudioOutput::setFade(value);
        persist();
    }

    bool volumeBalance() {
        return balanceEnabled;
    }

    void setVolumeBalance(bool value) {
        balanceEnabled = value;
        AudioOutput::setBalance(value);
        persist();
    }

    std::vector<std::string> outputDevices() {
        return AudioOutput::devices();
    }

    const std::string& outputDevice() {
        return outputName;
    }

    void setOutputDevice(const std::string& name) {
        if (name == outputName) {
            return;
        }
        outputName = name;
        AudioOutput::setDevice(name);
        persist();
    }

    void remember() {
        persist();
    }

    Mode mode() {
        return playMode;
    }

    void setMode(Mode value) {
        playMode = value;
        if (playMode == Mode::Shuffle) {
            reshuffle();
        }
        persist();
    }

    const char* modeName(Mode value) {
        return MODE_NAMES[(int) value];
    }

    Quality quality() {
        return preferred;
    }

    void setQuality(Quality value) {
        if (value == preferred) {
            return;
        }
        preferred = value;
        persist();
        if (current() != nullptr && status != State::Idle) {
            load(at, position(), status == State::Playing || (status == State::Loading && autoplay));
        }
    }

    const char* qualityName(Quality value) {
        return QUALITY_NAMES[(int) value];
    }

    const std::string& level() {
        return delivered;
    }

    bool trial() {
        return trialClip;
    }

    const std::string& likes() {
        return likeLabel;
    }
}
