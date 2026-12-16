#include <atomic>
#include <csignal>
#include <iostream>
#include <thread>

#include <juce_core/juce_core.h>

#include "Log.h"
#include "http/HttpApiServer.h"
#include "meter/MeterEngine.h"

static constexpr const char* kDefaultHost = "127.0.0.1";
static constexpr int kDefaultPort = 7712;

static std::atomic<int> gPendingSignal { 0 };

static void handleSignal (int signalNumber)
{
    gPendingSignal.store (signalNumber);
}

static void printUsage()
{
    std::cout
        << "Usage: houston_meter_service [options]\n"
        << "  --host <addr>              HTTP bind address (default: 127.0.0.1)\n"
        << "  --port <n>                 HTTP bind port    (default: 7712)\n"
        << "  --jack-name <name>         JACK client name  (default: houston_meter)\n"
        << "  --autostart-jack           Allow JACK to start automatically\n"
        << "  --allow-renamed-client     Allow JACK to rename the client if needed\n"
        << "  --help                     Show this help text\n";
}

int main (int argc, char* argv[])
{
    meter::log::configureStandardStreams();
    meter::log::info ("houston_meter_service startup");

    juce::String host = kDefaultHost;
    int port = kDefaultPort;
    juce::String clientName = meter::defaultJackClientName;
    bool autostartJack = false;
    bool allowRenamedClient = false;

    juce::StringArray args;
    for (int i = 1; i < argc; ++i)
        args.add (juce::String (argv[i]));

    for (int i = 0; i < args.size(); ++i)
    {
        const auto& arg = args[i];

        auto getNext = [&]() -> juce::String {
            return (i + 1 < args.size()) ? args[++i] : juce::String();
        };

        if (arg == "--host")                         host = getNext();
        else if (arg == "--port")                   port = getNext().getIntValue();
        else if (arg == "--jack-name")              clientName = getNext();
        else if (arg == "--autostart-jack")         autostartJack = true;
        else if (arg == "--allow-renamed-client")   allowRenamedClient = true;
        else if (arg == "--help")
        {
            printUsage();
            return 0;
        }
    }

    if (host.isEmpty())
        host = kDefaultHost;
    if (port <= 0)
        port = kDefaultPort;
    if (clientName.isEmpty())
        clientName = meter::defaultJackClientName;

    meter::log::info ("Parsed args host=" + host
                      + " port=" + juce::String (port)
                      + " jackName=" + clientName
                      + " autostartJack=" + juce::String (autostartJack ? "true" : "false")
                      + " allowRenamedClient=" + juce::String (allowRenamedClient ? "true" : "false"));

    meter::MeterEngine::Options engineOptions;
    engineOptions.jackClientName = clientName;
    engineOptions.noStartServer = ! autostartJack;
    engineOptions.useExactName = ! allowRenamedClient;

    meter::MeterEngine engine (engineOptions);
    HttpApiServer apiServer (engine);

    try
    {
        engine.start();
        meter::log::info ("HTTP bind attempt host=" + host + " port=" + juce::String (port));
        apiServer.start (host.toStdString(), port);
        meter::log::info ("HTTP bind result listening url=http://" + host + ":" + juce::String (port));
    }
    catch (const std::exception& e)
    {
        meter::log::error ("Fatal exception message=" + juce::String (e.what()));
        std::cerr << "Startup failed: " << e.what() << '\n';
        apiServer.stop();
        engine.close();
        return 1;
    }

    std::cout << "Starting Houston meter service\n";
    std::cout << "HTTP API listening on http://" << host << ":" << port << '\n';
    std::cout << "JACK ports: "
              << juce::JSON::toString (engine.portMap(), true)
              << '\n';

    std::signal (SIGINT, &handleSignal);
    std::signal (SIGTERM, &handleSignal);

    while (true)
    {
        const auto signalNumber = gPendingSignal.exchange (0);
        if (signalNumber != 0)
        {
            meter::log::info ("Signal received signal=" + juce::String (signalNumber));
            engine.requestShutdown (signalNumber == SIGTERM
                                        ? "Received SIGTERM"
                                        : "Received SIGINT");
        }

        if (apiServer.hasFailed())
        {
            const auto failureReason = apiServer.failureReason().trim();
            engine.requestShutdown (failureReason.isNotEmpty()
                                        ? "HTTP server failure: " + failureReason
                                        : "HTTP server failure");
        }

        if (engine.isShutdownRequested())
            break;

        std::this_thread::sleep_for (std::chrono::milliseconds (100));
    }

    {
        const auto shutdownHealth = engine.health();
        meter::log::info ("Shutdown reason="
                          + shutdownHealth["shutdown_reason"].toString().trim().replace ("\n", " "));
    }

    apiServer.stop();
    engine.close();
    meter::log::info ("houston_meter_service shutdown complete");
    return 0;
}
