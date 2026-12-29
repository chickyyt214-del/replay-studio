#pragma once
#include <Geode/Geode.hpp>
#include <Geode/binding/FMODAudioEngine.hpp>
#include <cstring>
#include <memory>
#include <utility>
#include <vector>

// Audio kept in memory (Windows only, max 3 minutes per take)
struct Mic {
    std::shared_ptr<FMOD::Sound> sound;
    FMOD::Channel* channel = nullptr;
    bool recording = false;
    double start = 0, length = 0;
    int rate = 48000;
    double pausedAt = -1;                              // seconds into the take
    std::vector<std::pair<double, double>> gaps;       // game time, seconds to skip

    // Never destroyed: FMOD may already be gone when the game exits
    static Mic& slot(int i) { static Mic* mics = new Mic[3]; return mics[i]; }
    static Mic& get() { return slot(0); }       // timeline audio in Studio
    static Mic& attempt() { return slot(1); }   // attempt being played
    static Mic& last() { return slot(2); }      // last finished attempt

    double position() {
        unsigned int samples = 0;
#ifdef GEODE_IS_WINDOWS
        FMODAudioEngine::sharedEngine()->m_system->getRecordPosition(0, &samples);
#endif
        return static_cast<double>(samples) / rate;
    }
    double end() const {
        double total = start + length;
        for (auto const& gap : gaps) total -= gap.second;
        return total;
    }
    void halt() {
        if (channel) channel->stop();
        channel = nullptr;
    }
    bool record(double at) {
#ifdef GEODE_IS_WINDOWS
        auto system = FMODAudioEngine::sharedEngine()->m_system;
        int drivers = 0, connected = 0, channels = 1;
        system->getRecordNumDrivers(&drivers, &connected);
        if (connected < 1) return false;
        halt();
        stop();
        system->getRecordDriverInfo(0, nullptr, 0, nullptr, &rate, nullptr, &channels, nullptr);
        // Reuse the buffer unless another take still needs it
        if (!sound || sound.use_count() > 1) {
            FMOD_CREATESOUNDEXINFO info{};
            info.cbsize = sizeof(info);
            info.numchannels = channels;
            info.defaultfrequency = rate;
            info.format = FMOD_SOUND_FORMAT_PCM16;
            info.length = rate * channels * 2 * 180;
            FMOD::Sound* made = nullptr;
            if (system->createSound(nullptr, FMOD_OPENUSER | FMOD_LOOP_OFF, &info, &made) != FMOD_OK) return false;
            sound = std::shared_ptr<FMOD::Sound>(made, [](FMOD::Sound* s) { s->release(); });
        }
        if (system->recordStart(0, sound.get(), false) != FMOD_OK) return false;
        start = at;
        length = 0;
        gaps.clear();
        pausedAt = -1;
        recording = true;
        return true;
#else
        return false;
#endif
    }
    void pause() {
        if (recording && pausedAt < 0) pausedAt = position();
    }
    void resume(double time) {
        if (!recording || pausedAt < 0) return;
        gaps.push_back({time, position() - pausedAt});
        pausedAt = -1;
    }
    void stop() {
#ifdef GEODE_IS_WINDOWS
        if (!recording) return;
        auto system = FMODAudioEngine::sharedEngine()->m_system;
        bool on = false;
        system->isRecording(0, &on);
        length = on ? position() : 180.0;
        system->recordStop(0);
        recording = false;
#endif
    }
    // A copy that only holds what was recorded, so many attempts fit in memory
    Mic compact() {
        Mic trimmed;
        stop();
        if (!sound || length <= 0) return trimmed;
        int channels = 1, bits = 16;
        sound->getFormat(nullptr, nullptr, &channels, &bits);
        unsigned int bytes = static_cast<unsigned int>(length * rate) * channels * bits / 8;
        if (bytes == 0) return trimmed;

        FMOD_CREATESOUNDEXINFO info{};
        info.cbsize = sizeof(info);
        info.numchannels = channels;
        info.defaultfrequency = rate;
        info.format = FMOD_SOUND_FORMAT_PCM16;
        info.length = bytes;
        FMOD::Sound* made = nullptr;
        auto system = FMODAudioEngine::sharedEngine()->m_system;
        if (system->createSound(nullptr, FMOD_OPENUSER | FMOD_LOOP_OFF, &info, &made) != FMOD_OK) return trimmed;
        trimmed.sound = std::shared_ptr<FMOD::Sound>(made, [](FMOD::Sound* s) { s->release(); });

        void *from = nullptr, *from2 = nullptr, *to = nullptr, *to2 = nullptr;
        unsigned int got = 0, got2 = 0, room = 0, room2 = 0;
        if (sound->lock(0, bytes, &from, &from2, &got, &got2) != FMOD_OK) return Mic{};
        if (made->lock(0, bytes, &to, &to2, &room, &room2) == FMOD_OK) {
            std::memcpy(to, from, got < room ? got : room);
            made->unlock(to, to2, room, room2);
        }
        sound->unlock(from, from2, got, got2);
        trimmed.rate = rate;
        trimmed.start = start;
        trimmed.length = length;
        trimmed.gaps = gaps;
        return trimmed;
    }
    void copy(Mic const& other) {
        halt();
        stop();
        *this = other;
        channel = nullptr;
        recording = false;
    }
    void sync(double time, bool playing, float speed) {
        if (!sound || recording || !playing || time < start || time >= end()) return halt();
        if (!channel) {
            double offset = time - start;
            for (auto const& gap : gaps)
                if (gap.first <= time) offset += gap.second;
            auto system = FMODAudioEngine::sharedEngine()->m_system;
            if (system->playSound(sound.get(), nullptr, true, &channel) != FMOD_OK) return;
            channel->setPosition(static_cast<unsigned>(offset * 1000), FMOD_TIMEUNIT_MS);
            channel->setPaused(false);
        }
        channel->setPitch(speed);
    }
    void clear() {
        halt();
        stop();
        sound.reset();
        length = 0;
        gaps.clear();
    }
};
