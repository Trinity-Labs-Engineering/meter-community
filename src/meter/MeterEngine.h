#pragma once

#include <jack/jack.h>
#include <juce_core/juce_core.h>

#include <atomic>
#include <chrono>

namespace meter
{

inline constexpr const char* defaultServiceName = "houston-meter";
inline constexpr const char* defaultJackClientName = "houston_meter";
inline constexpr float defaultClipThreshold = 0.999f;

class MeterEngine
{
public:
    struct Options
    {
        juce::String jackClientName { defaultJackClientName };
        bool noStartServer { true };
        bool useExactName { true };
        float clipThreshold { defaultClipThreshold };
    };

    MeterEngine();
    explicit MeterEngine (Options options);
    ~MeterEngine();

    void start();
    void close();

    juce::var health() const;
    juce::var snapshot() const;
    juce::var levels() const;
    juce::var portMap() const;
    juce::var handleApiAction (const juce::String& action,
                               const juce::var& params);

    bool isShutdownRequested() const noexcept;
    void requestShutdown (const juce::String& reason,
                          const juce::String& eventName = "shutdown requested");

private:
    struct ConnectionState
    {
        juce::StringArray leftSources;
        juce::StringArray rightSources;
        bool available { false };
        bool stereoAvailable { false };
    };

    static int jackProcessCallback (jack_nframes_t frames, void* ctx);
    static int jackBufferSizeCallback (jack_nframes_t frames, void* ctx);
    static int jackSampleRateCallback (jack_nframes_t frames, void* ctx);
    static int jackXRunCallback (void* ctx);
    static int jackGraphOrderCallback (void* ctx);
    static void jackShutdownCallback (void* ctx);

    int process (jack_nframes_t frames);
    int handleBufferSizeChange (jack_nframes_t frames);
    int handleSampleRateChange (jack_nframes_t frames);
    int handleXRun();
    void handleJackShutdown() noexcept;

    void closeJackClient() noexcept;
    void resetLevels (bool clearClipping);
    void setLastEvent (const juce::String& eventName);

    ConnectionState queryConnections() const;
    double getUptimeSeconds() const noexcept;
    juce::String currentShutdownReason() const;
    juce::String currentLastEvent() const;
    juce::String currentLastWarning() const;

    static juce::String describeJackStatus (jack_status_t status);
    static double amplitudeToDb (double amplitude) noexcept;
    static float applyRelease (float currentValue,
                               float blockValue,
                               double blockDurationSeconds,
                               double releaseSeconds) noexcept;
    static juce::var stringArrayToVar (const juce::StringArray& values);

    Options options;
    jack_client_t* client { nullptr };
    jack_port_t* postInL { nullptr };
    jack_port_t* postInR { nullptr };
    jack_port_t* postOutL { nullptr };
    jack_port_t* postOutR { nullptr };
    juce::String requestedJackClientName { defaultJackClientName };
    juce::String activeJackClientName { defaultJackClientName };

    std::atomic<bool> inputsConnected { false };
    std::atomic<int> sampleRate { 0 };
    std::atomic<int> bufferSize { 0 };
    std::atomic<int> xrunCount { 0 };
    std::atomic<int64_t> processBlockCount { 0 };
    std::atomic<float> peakL { 0.0f };
    std::atomic<float> peakR { 0.0f };
    std::atomic<float> rmsL { 0.0f };
    std::atomic<float> rmsR { 0.0f };
    std::atomic<float> peakMax { 0.0f };
    std::atomic<float> rmsMax { 0.0f };
    std::atomic<bool> clippedL { false };
    std::atomic<bool> clippedR { false };

    mutable juce::CriticalSection stateLock;
    juce::String lastEvent { "idle" };
    juce::String shutdownReason;
    std::chrono::steady_clock::time_point startedAt {};
    std::atomic<bool> shutdownRequested { false };
    std::atomic<bool> jackShutdownNotified { false };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (MeterEngine)
};

} // namespace meter
