#pragma once

#include "voice.hpp"

#include <filesystem>
#include <memory>
#include <string>

// Stellar's own hearing, for a computer without Voxtype (macOS, Windows, a Linux without it): the
// microphone is recorded here and a speech model writes what was said, on this computer: tinyasr where
// the build has it (Spanish or English, told from what is said), else whisper.cpp.
// It stands behind stellar::Voice as its engine, so dictation, orders and the Captain work the same;
// and it says what it understands while one still speaks, which Voxtype does only at the end.
namespace stellar {

class LocalVoice : public VoiceEngine {
public:
    // `levels`: where the microphone's loudness goes, a hundred times a second, for the wave.
    explicit LocalVoice(VoiceLevels* levels);
    ~LocalVoice() override;
    LocalVoice(const LocalVoice&) = delete;
    LocalVoice& operator=(const LocalVoice&) = delete;

    // Whether this build can hear by itself (it was built with tinyasr or whisper.cpp).
    static bool built_in();
    // The model: its file (STELLAR_VOICE_MODEL names another), its name and its size as words.
    static std::filesystem::path model_file();
    static const char* model_name();
    static const char* model_size();
    bool has_model() const;
    // Fetches the model, once. Returns at once: downloading() and progress() (0 to 1) say how it goes,
    // and problem() why it did not.
    void download();
    bool downloading() const;
    float progress() const;

    bool start(std::string& error) override;
    void stop() override;
    void cancel() override;
    Voice::Heard poll(std::string& text) override;
    // What is understood so far, while still listening: it grows and is corrected as more is said.
    std::string so_far() const;
    // Why the last dictation or download failed, as a sentence for the person.
    std::string problem() const;
    // For the captures, where a recording stands in for the microphone (STELLAR_VOICE_FILE) and the
    // clock is not the wall's: waits until words are understood, or until the last ones are written.
    void rehearse(bool until_written);

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

}
