#pragma once

#include <juce_core/juce_core.h>

#include <chrono>
#include <atomic>
#include <memory>
#include <string>
#include <thread>

namespace meter
{
    class MeterEngine;
}

namespace httplib
{
    class Server;
    class Response;
}

class HttpApiServer
{
public:
    explicit HttpApiServer (meter::MeterEngine& engine);
    ~HttpApiServer();

    void start (const std::string& host = "127.0.0.1",
                int port = 7712);

    void stop();
    bool hasFailed() const noexcept;
    bool isServing() const noexcept;
    juce::String failureReason() const;

private:
    meter::MeterEngine& engine;
    std::unique_ptr<httplib::Server> server;
    std::thread serverThread;
    std::chrono::steady_clock::time_point startedAt;
    std::atomic<bool> stopRequested { false };
    std::atomic<bool> serving { false };
    std::atomic<bool> failed { false };
    mutable juce::CriticalSection stateLock;
    juce::String lastFailureReason;

    static void addCorsHeaders (httplib::Response& res);
    static std::string varToJson (const juce::var& v);

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (HttpApiServer)
};
