#pragma once
#include "TasmotaDevice.h"
#include <functional>
#include <memory>

struct IMqttTransport {
    virtual ~IMqttTransport() = default;
    virtual void publish(const string& topic, const string& payload, bool retain) = 0;
    virtual void subscribe(const string& topic) = 0;
};

// The caller serializes onConnect, onMessage and onIdle. Clock returns Unix seconds.
class Bridge {
public:
    using Clock = std::function<time_t()>;
    Bridge(const Settings& settings, IMqttTransport& transport, CLog* log, Clock clock);
    void onConnect();
    void onMessage(const string& topic, const string& payload);
    void onIdle();

private:
    IMqttTransport& transport;
    CLog* m_Log;
    Clock clock;
    vector<CSensorType> sensors;
    CWBDevice m_tasmotaDevice;
    map<string, std::unique_ptr<TasmotaDevice>> devices;
    time_t m_lastIdle;

    void queryDevice(const string& name);
    void dispatch(const string& topic, const string& payload);
    void command(const string& device, const TasmotaDevice& dev, const string& control, const string& payload);
    void sendCommand(const string& device, const string& cmd, const string& data = "");
    void describe(TasmotaDevice& dev);
    void sendUpdate();
    void publishValues(const string_map& values);
};
