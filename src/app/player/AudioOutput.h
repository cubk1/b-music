#pragma once

#include <memory>
#include <string>
#include <vector>

class MediaSession;

namespace AudioOutput {

    bool open();
    void close();
    int sampleRate();
    void attach(std::shared_ptr<MediaSession> session);
    void detach(const MediaSession* session);
    void setVolume(float volume);
    void setFade(bool enabled);
    void setBalance(bool enabled);
    std::vector<std::string> devices();

    void setDevice(const std::string& name);
}
