#include "MeterEngine.h"

#include "Log.h"

#include <algorithm>
#include <cmath>
#include <stdexcept>
#include <utility>

namespace meter
{

namespace
{
constexpr double kPeakReleaseSeconds = 0.35;
constexpr double kRmsReleaseSeconds = 0.45;
constexpr double kMeterFloorDb = -120.0;

double roundTo (double value, double scale)
{
    return juce::roundToIntAccurate (value * scale) / scale;
}
}

MeterEngine::MeterEngine (Options optionsToUse)
    : options (std::move (optionsToUse)),
      startedAt (std::chrono::steady_clock::now())
{
}

MeterEngine::MeterEngine()
    : MeterEngine (Options())
{
}

MeterEngine::~MeterEngine()
{
    close();
}

void MeterEngine::start()
{
    if (client != nullptr)
        return;

    requestedJackClientName = options.jackClientName.trim();
    if (requestedJackClientName.isEmpty())
        requestedJackClientName = defaultJackClientName;

    activeJackClientName = requestedJackClientName;
    startedAt = std::chrono::steady_clock::now();
    sampleRate.store (0);
    bufferSize.store (0);
    xrunCount.store (0);
    processBlockCount.store (0);
    shutdownRequested.store (false);
    jackShutdownNotified.store (false);
    inputsConnected.store (false);
    resetLevels (true);

    {
        juce::ScopedLock lock (stateLock);
        lastEvent = "starting";
        shutdownReason.clear();
    }

    jack_options_t jackOptions = JackNullOption;
    if (options.noStartServer)
        jackOptions = static_cast<jack_options_t> (jackOptions | JackNoStartServer);
    if (options.useExactName)
        jackOptions = static_cast<jack_options_t> (jackOptions | JackUseExactName);

    meter::log::info ("JACK client open attempt requestedName=" + requestedJackClientName
                      + " noStartServer=" + juce::String (options.noStartServer ? "true" : "false")
                      + " useExactName=" + juce::String (options.useExactName ? "true" : "false"));

    jack_status_t status = static_cast<jack_status_t> (0);
    client = jack_client_open (requestedJackClientName.toRawUTF8(), jackOptions, &status);
    if (client == nullptr)
        throw std::runtime_error (describeJackStatus (status).toStdString());

    meter::log::info ("JACK client open result ok");

    try
    {
        if (auto* name = jack_get_client_name (client))
            activeJackClientName = juce::String (name);

        meter::log::info ("JACK active client name=" + activeJackClientName);

        postInL = jack_port_register (client,
                                      "post_in_l",
                                      JACK_DEFAULT_AUDIO_TYPE,
                                      JackPortIsInput,
                                      0);
        if (postInL == nullptr)
            throw std::runtime_error ("Failed to register JACK input port 'post_in_l'.");

        postInR = jack_port_register (client,
                                      "post_in_r",
                                      JACK_DEFAULT_AUDIO_TYPE,
                                      JackPortIsInput,
                                      0);
        if (postInR == nullptr)
            throw std::runtime_error ("Failed to register JACK input port 'post_in_r'.");

        postOutL = jack_port_register (client,
                                       "post_out_l",
                                       JACK_DEFAULT_AUDIO_TYPE,
                                       JackPortIsOutput,
                                       0);
        if (postOutL == nullptr)
            throw std::runtime_error ("Failed to register JACK output port 'post_out_l'.");

        postOutR = jack_port_register (client,
                                       "post_out_r",
                                       JACK_DEFAULT_AUDIO_TYPE,
                                       JackPortIsOutput,
                                       0);
        if (postOutR == nullptr)
            throw std::runtime_error ("Failed to register JACK output port 'post_out_r'.");

        meter::log::info ("JACK port registration result left="
                          + juce::String (jack_port_name (postInL))
                          + " right="
                          + juce::String (jack_port_name (postInR)));

        if (jack_set_process_callback (client, &MeterEngine::jackProcessCallback, this) != 0)
            throw std::runtime_error ("Failed to register the JACK process callback.");

        if (jack_set_buffer_size_callback (client, &MeterEngine::jackBufferSizeCallback, this) != 0)
            throw std::runtime_error ("Failed to register the JACK buffer-size callback.");

        if (jack_set_sample_rate_callback (client, &MeterEngine::jackSampleRateCallback, this) != 0)
            throw std::runtime_error ("Failed to register the JACK sample-rate callback.");

        if (jack_set_xrun_callback (client, &MeterEngine::jackXRunCallback, this) != 0)
            throw std::runtime_error ("Failed to register the JACK xrun callback.");

        if (jack_set_graph_order_callback (client, &MeterEngine::jackGraphOrderCallback, this) != 0)
            throw std::runtime_error ("Failed to register the JACK graph callback.");

        jack_on_shutdown (client, &MeterEngine::jackShutdownCallback, this);

        sampleRate.store ((int) jack_get_sample_rate (client));
        bufferSize.store ((int) jack_get_buffer_size (client));

        meter::log::info ("JACK activation attempt sampleRate="
                          + juce::String (sampleRate.load())
                          + " bufferSize="
                          + juce::String (bufferSize.load()));

        if (jack_activate (client) != 0)
            throw std::runtime_error ("Failed to activate the JACK client.");

        meter::log::info ("JACK activation result ok");
        setLastEvent ("ready");
    }
    catch (...)
    {
        meter::log::error ("JACK startup failed after client open; closing client");
        closeJackClient();
        throw;
    }
}

void MeterEngine::close()
{
    if (client == nullptr)
        return;

    meter::log::info ("Meter engine close requested");
    closeJackClient();
}

void MeterEngine::closeJackClient() noexcept
{
    auto* openClient = client;
    if (openClient == nullptr)
        return;

    if (! jackShutdownNotified.load())
    {
        jack_deactivate (openClient);
        jack_client_close (openClient);
    }
    else
    {
        meter::log::warn ("Skipping JACK client close after server shutdown notification");
    }

    inputsConnected.store (false);
    client = nullptr;
    postInL = nullptr;
    postInR = nullptr;
    postOutL = nullptr;
    postOutR = nullptr;
}

bool MeterEngine::isShutdownRequested() const noexcept
{
    return shutdownRequested.load() || jackShutdownNotified.load();
}

void MeterEngine::requestShutdown (const juce::String& reason,
                                   const juce::String& eventName)
{
    shutdownRequested.store (true);
    meter::log::info ("Shutdown requested reason=" + reason);

    juce::ScopedLock lock (stateLock);
    if (shutdownReason.isEmpty())
        shutdownReason = reason;
    if (eventName.isNotEmpty())
        lastEvent = eventName;
}

void MeterEngine::setLastEvent (const juce::String& eventName)
{
    juce::ScopedLock lock (stateLock);
    lastEvent = eventName;
}

void MeterEngine::resetLevels (bool clearClipping)
{
    peakL.store (0.0f);
    peakR.store (0.0f);
    rmsL.store (0.0f);
    rmsR.store (0.0f);
    peakMax.store (0.0f);
    rmsMax.store (0.0f);

    if (clearClipping)
    {
        clippedL.store (false);
        clippedR.store (false);
    }
}

int MeterEngine::jackProcessCallback (jack_nframes_t frames, void* ctx)
{
    return static_cast<MeterEngine*> (ctx)->process (frames);
}

int MeterEngine::jackBufferSizeCallback (jack_nframes_t frames, void* ctx)
{
    return static_cast<MeterEngine*> (ctx)->handleBufferSizeChange (frames);
}

int MeterEngine::jackSampleRateCallback (jack_nframes_t frames, void* ctx)
{
    return static_cast<MeterEngine*> (ctx)->handleSampleRateChange (frames);
}

int MeterEngine::jackXRunCallback (void* ctx)
{
    return static_cast<MeterEngine*> (ctx)->handleXRun();
}

void MeterEngine::jackShutdownCallback (void* ctx)
{
    static_cast<MeterEngine*> (ctx)->handleJackShutdown();
}

int MeterEngine::process (jack_nframes_t frames)
{
    if (frames == 0 || postInL == nullptr || postInR == nullptr
        || postOutL == nullptr || postOutR == nullptr)
        return 0;

    const auto* left = static_cast<const jack_default_audio_sample_t*> (
        jack_port_get_buffer (postInL, frames));
    const auto* right = static_cast<const jack_default_audio_sample_t*> (
        jack_port_get_buffer (postInR, frames));
    auto* outputLeft = static_cast<jack_default_audio_sample_t*> (
        jack_port_get_buffer (postOutL, frames));
    auto* outputRight = static_cast<jack_default_audio_sample_t*> (
        jack_port_get_buffer (postOutR, frames));

    double sumSquaresL = 0.0;
    double sumSquaresR = 0.0;
    float blockPeakL = 0.0f;
    float blockPeakR = 0.0f;
    bool blockClippedL = false;
    bool blockClippedR = false;

    const auto clipThreshold = std::max (0.0f, options.clipThreshold);

    for (jack_nframes_t i = 0; i < frames; ++i)
    {
        const auto leftValue = left != nullptr ? left[i] : 0.0f;
        const auto rightValue = right != nullptr ? right[i] : 0.0f;

        // The meter is intentionally transparent: preserve the stereo signal
        // for the next JACK client while measuring the incoming samples.
        if (outputLeft != nullptr)
            outputLeft[i] = leftValue;
        if (outputRight != nullptr)
            outputRight[i] = rightValue;

        const auto absLeft = std::abs (leftValue);
        const auto absRight = std::abs (rightValue);

        blockPeakL = std::max (blockPeakL, absLeft);
        blockPeakR = std::max (blockPeakR, absRight);
        sumSquaresL += (double) leftValue * (double) leftValue;
        sumSquaresR += (double) rightValue * (double) rightValue;
        blockClippedL = blockClippedL || absLeft >= clipThreshold;
        blockClippedR = blockClippedR || absRight >= clipThreshold;
    }

    const auto inverseFrames = 1.0 / std::max<double> (1.0, (double) frames);
    const auto blockRmsL = (float) std::sqrt (sumSquaresL * inverseFrames);
    const auto blockRmsR = (float) std::sqrt (sumSquaresR * inverseFrames);
    const auto blockDurationSeconds = (double) frames / std::max (1, sampleRate.load());

    const auto nextPeakL = applyRelease (peakL.load(), blockPeakL, blockDurationSeconds, kPeakReleaseSeconds);
    const auto nextPeakR = applyRelease (peakR.load(), blockPeakR, blockDurationSeconds, kPeakReleaseSeconds);
    const auto nextRmsL = applyRelease (rmsL.load(), blockRmsL, blockDurationSeconds, kRmsReleaseSeconds);
    const auto nextRmsR = applyRelease (rmsR.load(), blockRmsR, blockDurationSeconds, kRmsReleaseSeconds);

    peakL.store (nextPeakL);
    peakR.store (nextPeakR);
    rmsL.store (nextRmsL);
    rmsR.store (nextRmsR);
    peakMax.store (std::max (nextPeakL, nextPeakR));
    rmsMax.store (std::max (nextRmsL, nextRmsR));

    if (blockClippedL)
        clippedL.store (true);
    if (blockClippedR)
        clippedR.store (true);

    processBlockCount.fetch_add (1);
    return 0;
}

int MeterEngine::handleBufferSizeChange (jack_nframes_t frames)
{
    bufferSize.store ((int) frames);
    return 0;
}

int MeterEngine::handleSampleRateChange (jack_nframes_t frames)
{
    sampleRate.store ((int) frames);
    return 0;
}

int MeterEngine::handleXRun()
{
    xrunCount.fetch_add (1);
    return 0;
}

void MeterEngine::handleJackShutdown() noexcept
{
    jackShutdownNotified.store (true);
}

double MeterEngine::getUptimeSeconds() const noexcept
{
    const auto uptime = std::chrono::steady_clock::now() - startedAt;
    return roundTo (std::chrono::duration<double> (uptime).count(), 1000.0);
}

juce::String MeterEngine::currentShutdownReason() const
{
    juce::ScopedLock lock (stateLock);
    if (shutdownReason.isNotEmpty())
        return shutdownReason;

    if (jackShutdownNotified.load())
        return "JACK server shutdown";

    return {};
}

juce::String MeterEngine::currentLastEvent() const
{
    juce::ScopedLock lock (stateLock);
    return lastEvent;
}

juce::String MeterEngine::currentLastWarning() const
{
    if (jackShutdownNotified.load())
        return "JACK server shutdown.";

    const auto xruns = xrunCount.load();
    if (xruns > 0)
    {
        return "JACK reported "
             + juce::String (xruns)
             + " xrun"
             + (xruns == 1 ? "." : "s.");
    }

    return {};
}

MeterEngine::ConnectionState MeterEngine::queryConnections() const
{
    ConnectionState state;
    if (client == nullptr || jackShutdownNotified.load())
        return state;

    auto readConnections = [this] (jack_port_t* port, juce::StringArray& destination)
    {
        if (port == nullptr)
            return;

        if (const auto** connections = jack_port_get_all_connections (client, port))
        {
            for (int i = 0; connections[i] != nullptr; ++i)
                destination.addIfNotAlreadyThere (juce::String (connections[i]));

            jack_free (const_cast<char**> (connections));
        }
    };

    readConnections (postInL, state.leftSources);
    readConnections (postInR, state.rightSources);
    state.available = ! state.leftSources.isEmpty() || ! state.rightSources.isEmpty();
    state.stereoAvailable = ! state.leftSources.isEmpty() && ! state.rightSources.isEmpty();
    return state;
}

juce::var MeterEngine::health() const
{
    const auto connections = queryConnections();

    auto object = std::make_unique<juce::DynamicObject>();
    object->setProperty ("ok",
                         client != nullptr
                         && postInL != nullptr
                         && postInR != nullptr
                         && ! isShutdownRequested());
    object->setProperty ("service", defaultServiceName);
    object->setProperty ("jack_client_name", activeJackClientName);
    object->setProperty ("sample_rate", sampleRate.load());
    object->setProperty ("buffer_size", bufferSize.load());
    object->setProperty ("xrun_count", xrunCount.load());
    object->setProperty ("available", connections.available);
    object->setProperty ("uptime_seconds", getUptimeSeconds());
    object->setProperty ("shutdown_requested", isShutdownRequested());
    object->setProperty ("shutdown_reason", currentShutdownReason());
    return juce::var (object.release());
}

juce::var MeterEngine::portMap() const
{
    auto object = std::make_unique<juce::DynamicObject>();
    const auto jackReady = client != nullptr && ! jackShutdownNotified.load();

    const auto leftPortName = jackReady && postInL != nullptr
        ? juce::String (jack_port_name (postInL))
        : (activeJackClientName + ":post_in_l");
    const auto rightPortName = jackReady && postInR != nullptr
        ? juce::String (jack_port_name (postInR))
        : (activeJackClientName + ":post_in_r");

    object->setProperty ("post_in_l", leftPortName);
    object->setProperty ("post_in_r", rightPortName);
    const auto leftOutputName = jackReady && postOutL != nullptr
        ? juce::String (jack_port_name (postOutL))
        : (activeJackClientName + ":post_out_l");
    const auto rightOutputName = jackReady && postOutR != nullptr
        ? juce::String (jack_port_name (postOutR))
        : (activeJackClientName + ":post_out_r");
    object->setProperty ("post_out_l", leftOutputName);
    object->setProperty ("post_out_r", rightOutputName);
    return juce::var (object.release());
}

int MeterEngine::jackGraphOrderCallback (void* ctx)
{
    auto& engine = *static_cast<MeterEngine*> (ctx);
    // JACK invokes this outside the audio process callback when routing changes.
    // UI polling must never enumerate connections or synchronise with the graph.
    const bool left = engine.postInL != nullptr && jack_port_connected (engine.postInL) > 0;
    const bool right = engine.postInR != nullptr && jack_port_connected (engine.postInR) > 0;
    engine.inputsConnected.store (left || right);
    return 0;
}

juce::var MeterEngine::levels() const
{
    auto meterObject = std::make_unique<juce::DynamicObject>();
    meterObject->setProperty ("available", inputsConnected.load() && ! isShutdownRequested());
    meterObject->setProperty ("peak_l", (double) peakL.load());
    meterObject->setProperty ("peak_r", (double) peakR.load());
    meterObject->setProperty ("rms_l", (double) rmsL.load());
    meterObject->setProperty ("rms_r", (double) rmsR.load());
    meterObject->setProperty ("clipped_l", clippedL.load());
    meterObject->setProperty ("clipped_r", clippedR.load());
    auto root = std::make_unique<juce::DynamicObject>();
    root->setProperty ("meter", juce::var (meterObject.release()));
    return juce::var (root.release());
}

juce::var MeterEngine::snapshot() const
{
    const auto connections = queryConnections();
    const auto portNames = portMap();
    const auto jackReady = client != nullptr && ! jackShutdownNotified.load();

    const auto currentPeakL = peakL.load();
    const auto currentPeakR = peakR.load();
    const auto currentRmsL = rmsL.load();
    const auto currentRmsR = rmsR.load();
    const auto currentPeakMax = peakMax.load();
    const auto currentRmsMax = rmsMax.load();
    const auto currentDbPeak = amplitudeToDb (currentPeakMax);
    const auto currentDbRms = amplitudeToDb (currentRmsMax);

    auto serviceObject = std::make_unique<juce::DynamicObject>();
    serviceObject->setProperty ("ready", client != nullptr && ! isShutdownRequested());
    serviceObject->setProperty ("shutdown", isShutdownRequested());
    serviceObject->setProperty ("shutdown_requested", isShutdownRequested());
    serviceObject->setProperty ("shutdown_reason", currentShutdownReason());
    serviceObject->setProperty ("last_event", currentLastEvent());
    serviceObject->setProperty ("last_warning", currentLastWarning());
    serviceObject->setProperty ("uptime_seconds", getUptimeSeconds());

    auto jackObject = std::make_unique<juce::DynamicObject>();
    jackObject->setProperty ("client_name", activeJackClientName);
    jackObject->setProperty ("sample_rate", sampleRate.load());
    jackObject->setProperty ("buffer_size", bufferSize.load());
    jackObject->setProperty ("cpu_load_percent",
                             jackReady
                                 ? roundTo ((double) jack_cpu_load (client), 1000.0)
                                 : 0.0);
    jackObject->setProperty ("xrun_count", xrunCount.load());
    jackObject->setProperty ("process_block_count", juce::var ((juce::int64) processBlockCount.load()));
    jackObject->setProperty ("ports", portNames.clone());

    auto jackSources = std::make_unique<juce::DynamicObject>();
    jackSources->setProperty ("post_in_l", stringArrayToVar (connections.leftSources));
    jackSources->setProperty ("post_in_r", stringArrayToVar (connections.rightSources));
    jackObject->setProperty ("sources", juce::var (jackSources.release()));

    auto meterObject = std::make_unique<juce::DynamicObject>();
    meterObject->setProperty ("available", connections.available);
    meterObject->setProperty ("stereo_available", connections.stereoAvailable);
    meterObject->setProperty ("peak_l", roundTo ((double) currentPeakL, 1000000.0));
    meterObject->setProperty ("peak_r", roundTo ((double) currentPeakR, 1000000.0));
    meterObject->setProperty ("rms_l", roundTo ((double) currentRmsL, 1000000.0));
    meterObject->setProperty ("rms_r", roundTo ((double) currentRmsR, 1000000.0));
    meterObject->setProperty ("peak_max", roundTo ((double) currentPeakMax, 1000000.0));
    meterObject->setProperty ("rms_max", roundTo ((double) currentRmsMax, 1000000.0));
    meterObject->setProperty ("db", roundTo (currentDbPeak, 1000.0));
    meterObject->setProperty ("db_peak", roundTo (currentDbPeak, 1000.0));
    meterObject->setProperty ("db_rms", roundTo (currentDbRms, 1000.0));
    meterObject->setProperty ("clipped_l", clippedL.load());
    meterObject->setProperty ("clipped_r", clippedR.load());
    meterObject->setProperty ("sample_rate", sampleRate.load());
    meterObject->setProperty ("buffer_size", bufferSize.load());
    meterObject->setProperty ("xrun_count", xrunCount.load());
    meterObject->setProperty ("source_port_l",
                              connections.leftSources.isEmpty() ? juce::String() : connections.leftSources[0]);
    meterObject->setProperty ("source_port_r",
                              connections.rightSources.isEmpty() ? juce::String() : connections.rightSources[0]);
    meterObject->setProperty ("source_ports_l", stringArrayToVar (connections.leftSources));
    meterObject->setProperty ("source_ports_r", stringArrayToVar (connections.rightSources));
    meterObject->setProperty ("clip_threshold", roundTo ((double) options.clipThreshold, 1000.0));

    auto resolvedSources = std::make_unique<juce::DynamicObject>();
    resolvedSources->setProperty ("post_in_l", stringArrayToVar (connections.leftSources));
    resolvedSources->setProperty ("post_in_r", stringArrayToVar (connections.rightSources));
    meterObject->setProperty ("resolved_source_ports", juce::var (resolvedSources.release()));

    auto root = std::make_unique<juce::DynamicObject>();
    root->setProperty ("service", juce::var (serviceObject.release()));
    root->setProperty ("jack", juce::var (jackObject.release()));
    root->setProperty ("meter", juce::var (meterObject.release()));
    return juce::var (root.release());
}

juce::var MeterEngine::handleApiAction (const juce::String& action,
                                        const juce::var&)
{
    const auto actionName = action.trim().toLowerCase();
    if (actionName.isEmpty())
        throw std::invalid_argument ("'action' is required.");

    if (actionName == "service.shutdown")
    {
        requestShutdown ("Requested by API");

        auto result = std::make_unique<juce::DynamicObject>();
        result->setProperty ("shutdown_requested", true);
        return juce::var (result.release());
    }

    if (actionName == "meter.reset" || actionName == "meter.reset_all")
    {
        resetLevels (true);
        setLastEvent ("meter.reset");

        auto result = std::make_unique<juce::DynamicObject>();
        result->setProperty ("levels_reset", true);
        result->setProperty ("clipping_reset", true);
        return juce::var (result.release());
    }

    if (actionName == "meter.reset_levels")
    {
        resetLevels (false);
        setLastEvent ("meter.reset-levels");

        auto result = std::make_unique<juce::DynamicObject>();
        result->setProperty ("levels_reset", true);
        result->setProperty ("clipping_reset", false);
        return juce::var (result.release());
    }

    if (actionName == "meter.reset_clipping")
    {
        clippedL.store (false);
        clippedR.store (false);
        setLastEvent ("meter.reset-clipping");

        auto result = std::make_unique<juce::DynamicObject>();
        result->setProperty ("clipping_reset", true);
        return juce::var (result.release());
    }

    throw std::invalid_argument ("Unknown action '" + action.toStdString() + "'.");
}

juce::String MeterEngine::describeJackStatus (jack_status_t status)
{
    juce::StringArray messages;

    if (status & JackFailure)        messages.add ("JACK reported a generic client error.");
    if (status & JackInvalidOption)  messages.add ("JACK rejected one of the requested client options.");
    if (status & JackNameNotUnique)  messages.add ("The requested JACK client name is already in use.");
    if (status & JackServerFailed)   messages.add ("Unable to connect to the JACK server.");
    if (status & JackServerError)    messages.add ("The JACK server reported an internal error.");
    if (status & JackNoSuchClient)   messages.add ("The requested JACK client does not exist.");
    if (status & JackLoadFailure)    messages.add ("JACK could not load an internal client.");
    if (status & JackInitFailure)    messages.add ("JACK could not initialise the client.");
    if (status & JackShmFailure)     messages.add ("JACK shared-memory setup failed.");
    if (status & JackVersionError)   messages.add ("The JACK protocol version is incompatible.");
    if (status & JackBackendError)   messages.add ("The JACK backend reported an error.");
    if (status & JackClientZombie)   messages.add ("The JACK client is no longer usable.");

    if (messages.isEmpty())
        messages.add ("The JACK client could not be opened.");

    return messages.joinIntoString (" ");
}

double MeterEngine::amplitudeToDb (double amplitude) noexcept
{
    if (amplitude <= 0.0)
        return kMeterFloorDb;

    return std::max (kMeterFloorDb, 20.0 * std::log10 (amplitude));
}

float MeterEngine::applyRelease (float currentValue,
                                 float blockValue,
                                 double blockDurationSeconds,
                                 double releaseSeconds) noexcept
{
    if (blockValue >= currentValue)
        return blockValue;

    if (releaseSeconds <= 0.0 || blockDurationSeconds <= 0.0)
        return blockValue;

    const auto coefficient = (float) std::exp (-blockDurationSeconds / releaseSeconds);
    return std::max (blockValue, currentValue * coefficient);
}

juce::var MeterEngine::stringArrayToVar (const juce::StringArray& values)
{
    juce::Array<juce::var> array;
    for (const auto& value : values)
        array.add (juce::var (value));
    return juce::var (array);
}

} // namespace meter
