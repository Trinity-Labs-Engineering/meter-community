#include "HttpApiServer.h"

#include "Log.h"
#include "httplib.h"
#include "meter/MeterEngine.h"

#include <stdexcept>

void HttpApiServer::addCorsHeaders (httplib::Response& res)
{
    res.set_header ("Access-Control-Allow-Origin", "*");
    res.set_header ("Access-Control-Allow-Headers", "Content-Type");
    res.set_header ("Access-Control-Allow-Methods", "GET,POST,OPTIONS");
}

std::string HttpApiServer::varToJson (const juce::var& v)
{
    return juce::JSON::toString (v, true).toStdString();
}

HttpApiServer::HttpApiServer (meter::MeterEngine& engineToUse)
    : engine (engineToUse)
{
}

HttpApiServer::~HttpApiServer() { stop(); }

void HttpApiServer::start (const std::string& host,
                           int port)
{
    startedAt = std::chrono::steady_clock::now();
    stopRequested.store (false);
    serving.store (false);
    failed.store (false);
    {
        const juce::ScopedLock lock (stateLock);
        lastFailureReason.clear();
    }

    server = std::make_unique<httplib::Server>();

    server->Options (".*", [] (const httplib::Request&, httplib::Response& res)
    {
        addCorsHeaders (res);
        res.status = 204;
    });

    server->Get ("/", [] (const httplib::Request&, httplib::Response& res)
    {
        auto payload = std::make_unique<juce::DynamicObject>();
        payload->setProperty ("service", meter::defaultServiceName);

        auto endpoints = std::make_unique<juce::DynamicObject>();
        endpoints->setProperty ("health", "/health");
        endpoints->setProperty ("state", "/state");
        endpoints->setProperty ("levels", "/levels");
        endpoints->setProperty ("ports", "/ports");
        endpoints->setProperty ("api", "/api");
        payload->setProperty ("endpoints", juce::var (endpoints.release()));

        addCorsHeaders (res);
        res.set_content (varToJson (juce::var (payload.release())), "application/json");
    });

    server->Get ("/health", [this] (const httplib::Request&, httplib::Response& res)
    {
        addCorsHeaders (res);
        res.set_content (varToJson (engine.health()), "application/json");
    });

    server->Get ("/state", [this] (const httplib::Request&, httplib::Response& res)
    {
        addCorsHeaders (res);
        res.set_content (varToJson (engine.snapshot()), "application/json");
    });

    server->Get ("/levels", [this] (const httplib::Request&, httplib::Response& res)
    {
        addCorsHeaders (res);
        res.set_content (varToJson (engine.levels()), "application/json");
    });

    server->Get ("/ports", [this] (const httplib::Request&, httplib::Response& res)
    {
        addCorsHeaders (res);
        res.set_content (varToJson (engine.portMap()), "application/json");
    });

    server->Post ("/api", [this] (const httplib::Request& req, httplib::Response& res)
    {
        try
        {
            juce::var parsedBody;
            const auto parseResult = juce::JSON::parse (juce::String (req.body), parsedBody);
            if (parseResult.failed())
                throw std::invalid_argument ("Invalid JSON body: " + parseResult.getErrorMessage().toStdString());

            auto* bodyObject = parsedBody.getDynamicObject();
            if (bodyObject == nullptr)
                throw std::invalid_argument ("The request body must be a JSON object.");

            const auto action = bodyObject->getProperty ("action").toString().trim();
            auto params = bodyObject->hasProperty ("params")
                ? bodyObject->getProperty ("params")
                : juce::var (new juce::DynamicObject());

            if (params.isVoid() || params.isUndefined())
                params = juce::var (new juce::DynamicObject());
            if (params.getDynamicObject() == nullptr)
                throw std::invalid_argument ("'params' must be a JSON object when provided.");

            auto payload = std::make_unique<juce::DynamicObject>();
            payload->setProperty ("ok", true);
            payload->setProperty ("action", action);
            payload->setProperty ("result", engine.handleApiAction (action, params));
            payload->setProperty ("state", engine.snapshot());

            addCorsHeaders (res);
            res.set_content (varToJson (juce::var (payload.release())), "application/json");
        }
        catch (const std::invalid_argument& error)
        {
            auto payload = std::make_unique<juce::DynamicObject>();
            payload->setProperty ("ok", false);
            payload->setProperty ("error", juce::String (error.what()));

            addCorsHeaders (res);
            res.status = 400;
            res.set_content (varToJson (juce::var (payload.release())), "application/json");
        }
        catch (const std::exception& error)
        {
            auto payload = std::make_unique<juce::DynamicObject>();
            payload->setProperty ("ok", false);
            payload->setProperty ("error", juce::String (error.what()));

            addCorsHeaders (res);
            res.status = 500;
            res.set_content (varToJson (juce::var (payload.release())), "application/json");
        }
    });

    server->set_error_handler ([] (const httplib::Request& req, httplib::Response& res)
    {
        addCorsHeaders (res);
        if (res.status == 404)
        {
            auto payload = std::make_unique<juce::DynamicObject>();
            payload->setProperty ("ok", false);
            payload->setProperty ("error",
                                  juce::String ("Unknown endpoint '")
                                      + juce::String (req.path.c_str())
                                      + "'.");
            res.set_content (varToJson (juce::var (payload.release())), "application/json");
        }
    });

    if (! server->bind_to_port (host, port))
        throw std::runtime_error ("Failed to bind HTTP API to "
                                  + host + ":" + std::to_string (port) + ".");

    meter::log::info ("HTTP bind result ok host=" + juce::String (host) + " port=" + juce::String (port));

    serverThread = std::thread ([this]
    {
        serving.store (true);
        meter::log::info ("HTTP listener thread started");

        try
        {
            const auto ok = server->listen_after_bind();
            serving.store (false);

            if (! stopRequested.load() && ! ok)
            {
                failed.store (true);
                {
                    const juce::ScopedLock lock (stateLock);
                    lastFailureReason = "HTTP listener stopped unexpectedly.";
                }
                meter::log::error ("HTTP listener stopped unexpectedly");
                return;
            }

            meter::log::info (stopRequested.load()
                                  ? "HTTP listener stopped cleanly"
                                  : "HTTP listener exited");
        }
        catch (const std::exception& e)
        {
            serving.store (false);
            failed.store (true);
            {
                const juce::ScopedLock lock (stateLock);
                lastFailureReason = juce::String (e.what());
            }
            meter::log::error ("HTTP listener exception: " + juce::String (e.what()));
        }
        catch (...)
        {
            serving.store (false);
            failed.store (true);
            {
                const juce::ScopedLock lock (stateLock);
                lastFailureReason = "Unknown HTTP listener exception.";
            }
            meter::log::error ("HTTP listener exception: unknown");
        }
    });
}

void HttpApiServer::stop()
{
    stopRequested.store (true);

    if (server)
        server->stop();

    if (serverThread.joinable())
        serverThread.join();

    serving.store (false);
    server.reset();
}

bool HttpApiServer::hasFailed() const noexcept
{
    return failed.load();
}

bool HttpApiServer::isServing() const noexcept
{
    return serving.load();
}

juce::String HttpApiServer::failureReason() const
{
    const juce::ScopedLock lock (stateLock);
    return lastFailureReason;
}
