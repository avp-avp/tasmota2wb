#include "MqttConnection.h"

CMqttConnection::CMqttConnection(const Settings& settings, CLog* log)
    : mosquittopp(PACKAGE_STRING __TIME__), m_Log(log),
      bridge(settings, *this, log, [] { return time(nullptr); })
{
    m_Log->Printf(0, "Starting tasmota2wb. Connect to %s.", settings.host.c_str());
    connect(settings.host.c_str());
    loop_start();
}

CMqttConnection::~CMqttConnection()
{
    loop_stop(true);
}

void CMqttConnection::on_connect(int rc)
{
    std::lock_guard<std::mutex> lock(mutex);
    m_Log->Printf(1, "mqtt::on_connect(%d)", rc);
    if (rc == 0) bridge.onConnect();
}

void CMqttConnection::on_disconnect(int rc)
{
    m_Log->Printf(1, "mqtt::on_disconnect(%d)", rc);
}

void CMqttConnection::on_message(const mosquitto_message* message)
{
    string payload;
    if (message->payload && message->payloadlen > 0) {
        const char* data = static_cast<const char*>(message->payload);
        payload.assign(data, strnlen(data, message->payloadlen));
    }
    std::lock_guard<std::mutex> lock(mutex);
    bridge.onMessage(message->topic, payload);
}

void CMqttConnection::onIdle()
{
    std::lock_guard<std::mutex> lock(mutex);
    bridge.onIdle();
}

void CMqttConnection::on_log(int level, const char *str)
{
	m_Log->Printf(10, "mqtt::on_log(%d, %s)", level, str);
}

void CMqttConnection::on_error()
{
	m_Log->Printf(1, "mqtt::on_error()");
}

void CMqttConnection::subscribe(const string &topic) {
    int rc = mosqpp::mosquittopp::subscribe(NULL, topic.c_str());
    m_Log->Printf(rc ? 0 : 5, "subscribe topic=%s rc=%d", topic.c_str(), rc);
}

void CMqttConnection::publish(const string &topic, const string &payload, bool retain) {
    int rc = mosqpp::mosquittopp::publish(NULL, topic.c_str(), payload.length(), payload.c_str(), 0, retain);
    m_Log->Printf(rc ? 0 : 5, "publish topic=%s retain=%d rc=%d", topic.c_str(), retain, rc);
}
