#include "Bridge.h"
#include "JsonUtils.h"

Bridge::Bridge(const Settings& settings, IMqttTransport& transport, CLog* log, Clock clock)
    : transport(transport), m_Log(log), clock(clock), sensors(settings.sensors),
      m_tasmotaDevice("tasmota", "Tasmota"), m_lastIdle(clock())
{
    m_tasmotaDevice.addControl("log");
}

void Bridge::onConnect()
{
    for (const auto& device : devices) {
        if (device.second->pending) continue;
        describe(*device.second);
        transport.subscribe("/devices/"+device.first+"/controls/+/on");
    }
    transport.subscribe("/devices/tasmota/controls/+/on");
    transport.subscribe("tele/#");
    transport.subscribe("stat/#");
    string_map values;
    m_tasmotaDevice.createDeviceValues(values);
    publishValues(values);
}

void Bridge::queryDevice(const string& name)
{
    auto& device = devices[name];
    if (!device) {
        device.reset(new TasmotaDevice(name, clock()));
        m_Log->Printf(2, "New device %s. Query status.", name.c_str());
    }
    sendCommand(name, "Status", "0");
    sendCommand(name, "SetOption80");
    device->lastStatusRequest = clock();
}

void Bridge::onMessage(const string& topic, const string& payload)
{
    m_Log->Printf(5, "on_message(%s)", topic.c_str());
    try {
        dispatch(topic, payload);
    } catch (CHaException& ex) {
        m_Log->Printf(0, "Exception %s (%d)", ex.GetMsg().c_str(), ex.GetCode());
    } catch (const std::exception& ex) {
        m_Log->Printf(0, "Exception: %s", ex.what());
    }
}

void Bridge::dispatch(const string& topic, const string& payload)
{
    string_vector parts;
    SplitString(topic, '/', parts);
    if (parts.size() < 3) return;

    if (parts[0].empty() && parts[1] == "devices") {
        if (parts.size() != 6 || parts[2] == "tasmota" || parts[3] != "controls" || parts[5] != "on") return;
        auto it = devices.find(parts[2]);
        if (it != devices.end()) command(it->first, *it->second, parts[4], payload);
        return;
    }

    bool tele = parts[0] == "tele";
    if (!tele && parts[0] != "stat") return;
    const string& name = parts[1];
    const string& kind = parts[2];
    auto it = devices.find(name);
    if (it != devices.end()) {
        it->second->seen(clock());
        sendUpdate();
        if (it->second->pending && it->second->lastStatusRequest + 60 < clock()) queryDevice(name);
    }

    if (tele && kind == "INFO1") {
        auto info = parseJson(payload);
        if (info.isMember("Module") && info.isMember("Version"))
            m_Log->Printf(0, "%s M:%s V:%s", name.c_str(), info["Module"].asString().c_str(), info["Version"].asString().c_str());
        return;
    }
    if (it == devices.end()) {
        if (tele && kind == "LWT" && payload == "Online") queryDevice(name);
        return;
    }
    auto& dev = *it->second;
    if (tele) {
        if (kind == "STATE") {
            dev.applyState(parseJson(payload), m_Log);
            sendUpdate();
        } else if (kind == "SENSOR") {
            auto obj = parseJson(payload);
            bool added = dev.applyOpenTherm(obj);
            added = dev.applySensors(obj, sensors, m_Log) || added;
            if (!dev.pending) {
                if (added) describe(dev);
                sendUpdate();
            }
        } else if (kind == "LWT") {
            if (payload == "Online") sendCommand(name, "status");
            else if (payload == "Offline") {
                dev.wbDevice.set("ip", "Offline");
                sendUpdate();
            }
        }
    } else if (kind.find("STATUS") == 0 || kind == "RESULT" || kind == "STATE" || kind == "SETOPTION") {
        auto obj = parseJson(payload);
        if (kind != "STATE" && dev.collectStatus(obj, sensors, m_Log)) {
            describe(dev);
            dev.pending = false;
            sendUpdate();
            transport.subscribe("/devices/"+name+"/controls/+/on");
        }
        if (kind == "RESULT" || kind == "STATE") {
            dev.applyResult(obj, m_Log);
            sendUpdate();
        } else if (kind == "STATUS11" && obj.isObject()) {
            dev.applyState(obj["StatusSTS"], m_Log);
            sendUpdate();
        }
    } else if (kind == "DIMMER" || kind == "CT") {
        dev.applyState(parseJson(payload), m_Log);
        sendUpdate();
    } else if (dev.hasLightControls()) {
        const auto first = payload.find_first_not_of(" \t\r\n");
        if (first != string::npos && payload[first] == '{' &&
            dev.applyLightReply(parseJson(payload), m_Log)) {
            sendUpdate();
        }
    }
}

void Bridge::command(const string& device, TasmotaDevice& dev, const string& control, const string& payload)
{
    if (dev.pending || !dev.wbDevice.controlExists(control))
        return;

    const auto* channel = dev.wbDevice.getControl(control);
    if (channel->Readonly) return;

    if (!channel->Source.empty()) {
        sendCommand(device, channel->Source, payload);
    } else if(control=="Down") {
        sendCommand(device, "POWER1", "0");
        sendCommand(device, "POWER2", "1");
    } else if(control=="Up") {
        sendCommand(device, "POWER2", "0");
        sendCommand(device, "POWER1", "1");
    } else if(control=="Stop") {
        sendCommand(device, "POWER2", "0");
        sendCommand(device, "POWER1", "0");
    } else if(control=="CH target") {
        sendCommand(device, "ot_tboiler", payload);
    } else if(control=="HW target") {
        sendCommand(device, "ot_twater", payload);
    } else if(control=="Central heating") {
        sendCommand(device, "ot_ch", payload);
    }
}

void Bridge::sendCommand(const string& device, const string& cmd, const string& data)
{
    transport.publish("cmnd/"+device+"/"+cmd, data, false);
}

void Bridge::describe(TasmotaDevice& dev)
{
    string params;
    if (dev.relayCount>0) params+="Relays: "+itoa(dev.relayCount)+". ";
    if (dev.channelCount>0) params+="Channels: "+itoa(dev.channelCount)+". ";
    if (dev.isShutter) params+="Has shutter. ";
    if (dev.isOpentherm) params+="Has opentherm. ";

    m_Log->Printf(0, "Create %s(%s). %s", dev.wbDevice.getName().c_str(), dev.wbDevice.getDescription().c_str(), params.c_str());
    string_map values;
    dev.wbDevice.createDeviceValues(values);
    Json::StreamWriterBuilder writer;
    writer["indentation"] = "";
    for (const auto& sensor : dev.sensorMetadata) {
        string base = dev.wbDevice.getTopic(sensor.first);
        values[base + "/meta"] = Json::writeString(writer, sensor.second);
        if (sensor.second.isMember("order"))
            values[base + "/meta/order"] = sensor.second["order"].asString();
    }
    publishValues(values);
}

void Bridge::publishValues(const string_map& values)
{
    for (const auto& value : values) transport.publish(value.first, value.second, true);
}

void Bridge::sendUpdate()
{
    string_map values;
    m_tasmotaDevice.updateValues(values);
    for (const auto& entry : devices) entry.second->wbDevice.updateValues(values);
    publishValues(values);
}

void Bridge::onIdle()
{
    auto now = clock();
    if (m_lastIdle + 10 > now) return;
    m_lastIdle = now;
    for (auto& entry : devices) {
        auto& dev = *entry.second;
        if (dev.wbDevice.getS("ip") != "Offline" && dev.lastMessage + 300 < now)
            dev.wbDevice.set("ip", "Offline");
    }
    sendUpdate();
}
