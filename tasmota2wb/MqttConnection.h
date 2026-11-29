#pragma once
#include "Bridge.h"
#include <mutex>
#if __has_include(<mosquitto/libmosquittopp.h>)
#include <mosquitto/libmosquittopp.h>
#else
#include <mosquittopp.h>
#endif

class CMqttConnection : public mosqpp::mosquittopp, private IMqttTransport {
public:
    CMqttConnection(const Settings& settings, CLog* log);
    ~CMqttConnection();
    void onIdle();
private:
    CLog* m_Log;
    std::mutex mutex;
    Bridge bridge;
    void on_connect(int rc) override;
    void on_disconnect(int rc) override;
    void on_message(const mosquitto_message* message) override;
    void on_log(int level, const char* str) override;
    void on_error() override;
    void publish(const string& topic, const string& payload, bool retain) override;
    void subscribe(const string& topic) override;
};
