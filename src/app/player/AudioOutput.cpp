#include "app/player/AudioOutput.h"
#include "app/player/MediaSession.h"

#include <miniaudio.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstring>
#include <mutex>
#include <vector>

namespace AudioOutput {

    namespace {
        constexpr float FADE_SECONDS = 0.015f;
        constexpr float MUSIC_FADE_SECONDS = 0.9f;
        constexpr float BALANCE_TARGET = 0.15f;
        constexpr float BALANCE_MIN = 0.2f;
        constexpr float BALANCE_MAX = 2.0f;
        constexpr std::chrono::seconds DEVICE_CACHE_SECONDS{5};

        struct DeviceEntry {
            std::string name;
            ma_device_id id;
        };

        ma_context context;
        bool contextReady = false;
        ma_device audioDevice;
        bool ready = false;
        std::mutex sourceLock;
        std::shared_ptr<MediaSession> source;
        std::atomic<float> volume{1.0f};
        std::atomic<bool> fade{false};
        std::atomic<bool> balance{false};
        std::string preferredDevice;
        std::vector<DeviceEntry> deviceEntries;
        bool deviceCacheValid = false;
        std::chrono::steady_clock::time_point deviceCacheAt;

        float gain = 0.0f;
        float balanceGain = 1.0f;
        float balancePower = 0.0f;
        bool balancePrimed = false;
        bool balanceWasOn = false;

        void render(ma_device* target, void* output, const void* input, ma_uint32 frameCount);

        bool ensureContext() {
            if (contextReady) {
                return true;
            }
            ma_context_config config = ma_context_config_init();
            if (ma_context_init(nullptr, 0, &config, &context) != MA_SUCCESS) {
                return false;
            }
            contextReady = true;
            return true;
        }

        void refreshDevices() {
            deviceEntries.clear();
            deviceCacheAt = std::chrono::steady_clock::now();
            deviceCacheValid = true;
            if (!ensureContext()) {
                return;
            }
            ma_device_info* playback = nullptr;
            ma_uint32 count = 0;
            if (ma_context_get_devices(&context, &playback, &count, nullptr, nullptr) != MA_SUCCESS) {
                return;
            }
            for (ma_uint32 i = 0; i < count; i++) {
                if (playback[i].name[0] == '\0') {
                    continue;
                }
                bool duplicate = false;
                for (const DeviceEntry& entry : deviceEntries) {
                    if (entry.name == playback[i].name) {
                        duplicate = true;
                        break;
                    }
                }
                if (!duplicate) {
                    deviceEntries.push_back({playback[i].name, playback[i].id});
                }
            }
        }

        const ma_device_id* findDevice(const std::string& name) {
            if (name.empty()) {
                return nullptr;
            }
            for (const DeviceEntry& entry : deviceEntries) {
                if (entry.name == name) {
                    return &entry.id;
                }
            }
            refreshDevices();
            for (const DeviceEntry& entry : deviceEntries) {
                if (entry.name == name) {
                    return &entry.id;
                }
            }
            return nullptr;
        }

        bool startDevice() {
            ma_device_config config = ma_device_config_init(ma_device_type_playback);
            config.playback.format = ma_format_f32;
            config.playback.channels = 2;
            config.sampleRate = 0;
            config.dataCallback = render;
            const ma_device_id* selected = findDevice(preferredDevice);
            config.playback.pDeviceID = selected;
            ma_result result = MA_ERROR;
            if (ensureContext()) {
                result = ma_device_init(&context, &config, &audioDevice);
                if (result != MA_SUCCESS && selected != nullptr) {
                    config.playback.pDeviceID = nullptr;
                    result = ma_device_init(&context, &config, &audioDevice);
                }
            }
            if (result != MA_SUCCESS) {
                config.playback.pDeviceID = nullptr;
                result = ma_device_init(nullptr, &config, &audioDevice);
            }
            if (result != MA_SUCCESS) {
                return false;
            }
            if (ma_device_start(&audioDevice) != MA_SUCCESS) {
                ma_device_uninit(&audioDevice);
                return false;
            }
            ready = true;
            return true;
        }

        void updateBalance(const float* samples, int frames, int sampleRate) {
            double sum = 0.0;
            for (int i = 0; i < frames; i++) {
                double left = samples[i * 2];
                double right = samples[i * 2 + 1];
                sum += left * left + right * right;
            }
            float power = (float) (sum / (2.0 * frames));
            if (power <= 1e-7f) {
                balancePower *= 0.98f;
                return;
            }
            float rate = sampleRate > 0 ? (float) sampleRate : 48000.0f;
            if (!balancePrimed) {
                balancePrimed = true;
                balancePower = power;
            } else {
                float window = 1.0f - std::exp(-(float) frames / (rate * 0.4f));
                balancePower += (power - balancePower) * window;
            }
            float rms = std::sqrt(std::max(balancePower, 1e-7f));
            float wanted = std::clamp(BALANCE_TARGET / rms, BALANCE_MIN, BALANCE_MAX);
            float seconds = wanted < balanceGain ? 0.25f : 1.0f;
            float smooth = 1.0f - std::exp(-(float) frames / (rate * seconds));
            balanceGain += (wanted - balanceGain) * smooth;
        }

        void render(ma_device* target, void* output, const void*, ma_uint32 frameCount) {
            float* samples = (float*) output;
            std::memset(samples, 0, (size_t) frameCount * 2 * sizeof(float));
            std::lock_guard<std::mutex> guard(sourceLock);
            MediaSession* session = source.get();
            float wanted = session != nullptr && !session->paused() ? 1.0f : 0.0f;
            int pulled = 0;
            if (session != nullptr && (wanted > 0.0f || gain > 0.0001f)) {
                pulled = session->pull(samples, (int) frameCount);
            }
            float fadeSeconds = fade.load() ? MUSIC_FADE_SECONDS : FADE_SECONDS;
            float fadeStep = 1.0f / (fadeSeconds * (float) target->sampleRate);
            float level = volume.load();
            bool useBalance = balance.load();
            if (useBalance != balanceWasOn) {
                balanceWasOn = useBalance;
                balancePower = 0.0f;
                balancePrimed = false;
            }
            float balanceFrom = balanceGain;
            float balanceTo = balanceFrom;
            if (useBalance) {
                if (pulled > 0) {
                    updateBalance(samples, pulled, target->sampleRate);
                }
                balanceTo = balanceGain;
            } else if (balanceFrom != 1.0f) {
                float rate = target->sampleRate > 0 ? (float) target->sampleRate : 48000.0f;
                float smooth = 1.0f - std::exp(-(float) frameCount / (rate * 0.15f));
                balanceTo = balanceFrom + (1.0f - balanceFrom) * smooth;
            }
            float balanceStep = (balanceTo - balanceFrom) / (float) std::max<ma_uint32>(frameCount, 1);
            for (ma_uint32 i = 0; i < frameCount; i++) {
                gain += std::clamp(wanted - gain, -fadeStep, fadeStep);
                float scale = gain * level;
                scale *= balanceFrom + balanceStep * (float) (i + 1);
                samples[i * 2] *= scale;
                samples[i * 2 + 1] *= scale;
            }
            balanceGain = balanceTo;
        }
    }

    bool open() {
        if (ready) {
            return true;
        }
        return startDevice();
    }

    void close() {
        if (!ready) {
            return;
        }
        ma_device_uninit(&audioDevice);
        ready = false;
        std::lock_guard<std::mutex> guard(sourceLock);
        source.reset();
    }

    int sampleRate() {
        return ready ? (int) audioDevice.sampleRate : 0;
    }

    void attach(std::shared_ptr<MediaSession> session) {
        std::shared_ptr<MediaSession> previous;
        {
            std::lock_guard<std::mutex> guard(sourceLock);
            if (source == session) {
                return;
            }
            previous = std::move(source);
            source = std::move(session);
            gain = 0.0f;
            balanceGain = 1.0f;
            balancePower = 0.0f;
            balancePrimed = false;
        }
    }

    void detach(const MediaSession* session) {
        std::shared_ptr<MediaSession> previous;
        {
            std::lock_guard<std::mutex> guard(sourceLock);
            if (source.get() != session) {
                return;
            }
            previous = std::move(source);
            gain = 0.0f;
            balanceGain = 1.0f;
            balancePower = 0.0f;
            balancePrimed = false;
        }
    }

    void setVolume(float value) {
        volume = std::clamp(value, 0.0f, 1.0f);
    }

    void setFade(bool enabled) {
        fade = enabled;
    }

    void setBalance(bool enabled) {
        balance = enabled;
    }

    std::vector<std::string> devices() {
        if (!deviceCacheValid || std::chrono::steady_clock::now() - deviceCacheAt > DEVICE_CACHE_SECONDS) {
            refreshDevices();
        }
        std::vector<std::string> names;
        names.reserve(deviceEntries.size());
        for (const DeviceEntry& entry : deviceEntries) {
            names.push_back(entry.name);
        }
        return names;
    }

    void setDevice(const std::string& name) {
        if (name == preferredDevice) {
            return;
        }
        preferredDevice = name;
        deviceCacheValid = false;
        std::shared_ptr<MediaSession> keep;
        {
            std::lock_guard<std::mutex> guard(sourceLock);
            keep = std::move(source);
            gain = 0.0f;
            balanceGain = 1.0f;
            balancePower = 0.0f;
            balancePrimed = false;
        }
        if (!ready && !keep) {
            return;
        }
        if (ready) {
            ma_device_uninit(&audioDevice);
            ready = false;
        }
        startDevice();
        if (!keep) {
            return;
        }
        std::lock_guard<std::mutex> guard(sourceLock);
        source = std::move(keep);
    }
}
