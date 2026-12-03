#include <algorithm>
#include "TasmotaDevice.h"
#include "JsonUtils.h"

namespace {
const struct { const char* name; const char* min; const char* max; } lightControls[] = {
    {"Dimmer", "0", "100"},
    {"CT", "153", "500"},
};
}

TasmotaDevice::TasmotaDevice(const string& name, time_t now)
    : wbDevice(name, name), lastMessage(now)
{
    wbDevice.addControl("lastSeen", CWBControl::Generic, true);
    wbDevice.set("lastSeen", now);
    wbDevice.addControl("ip");
    wbDevice.set("ip", "Unknown");
}

void TasmotaDevice::seen(time_t now)
{
    lastMessage = now;
    wbDevice.set("lastSeen", itoa(now));
    if (wbDevice.getS("ip") == "Offline") wbDevice.set("ip", ip);
}

static int countEntity(const string& prefix, const Json::Value& values){
    if (values.isMember(prefix)) return 1;

    for (int count = 16; count>=0; count--) {
        if (values.isMember(prefix+itoa(count))) return count;
    }

    return 0;
}

bool TasmotaDevice::collectStatus(const Json::Value& obj, const vector<CSensorType>& sensors, CLog* log)
{
    if (!pending) return false;
    const auto names = obj.getMemberNames();
    if (names.size() != 1) return false;
    const string& part = names.front();
    if (part != "Status" && part != "StatusSTS" && part != "StatusNET" && part != "SetOption80") return false;
    statusParts[part] = obj[part];
    if (statusParts.size() != 4) return false;

    const auto& status = statusParts["Status"];
    if (status.isMember("FriendlyName") && status["FriendlyName"].isArray())
        wbDevice.enrichDevice("name", status["FriendlyName"][0].asString());

    isShutter = statusParts["SetOption80"] == "ON";
    const auto& status11 = statusParts["StatusSTS"];
    const string deviceName = wbDevice.getName();
    relayCount = countEntity("POWER", status11);
    channelCount = countEntity("Channel", status11);

    if (channelCount>0) { // Dimmer
        for (int i=0;i<channelCount;i++) {
            string tsmCtl = status11.isMember("Channel") ? "Channel" : "Channel"+itoa(i+1);
            if (!status11.isMember(tsmCtl)) continue;
            if (status11[tsmCtl].isArray()) {
                log->Printf(4, "Add %s is Array", (deviceName+"/"+tsmCtl).c_str());
            } else {
                string wbCtl = "C"+itoa(i+1);
                wbDevice.addControl(wbCtl, CWBControl::Range, false, tsmCtl);
                int val = status11[tsmCtl].asInt();
                wbDevice.set(wbCtl, val);
                log->Printf(4, "Add %s", (deviceName+"/"+wbCtl).c_str());
            }
        }
    }

    for (int i=0;i<relayCount;i++) {
        string tsmCtl = status11.isMember("POWER") ? "POWER" : "POWER"+itoa(i+1);
        if (!status11.isMember(tsmCtl)) continue;
        if (isShutter && i<2) {
            if (i==0) {
                wbDevice.addControl("Up", CWBControl::PushButton, false);
                wbDevice.addControl("Down", CWBControl::PushButton, false);
                wbDevice.addControl("Stop", CWBControl::PushButton, false);
            }
        } else {
            string wbCtl = "K"+itoa(i+1);
            wbDevice.addControl(wbCtl, CWBControl::Switch, false, tsmCtl);
            bool power = status11[tsmCtl]=="ON";
            wbDevice.set(wbCtl, power?"1":"0");
            log->Printf(4, "Add %s", (deviceName+"/"+wbCtl).c_str());
        }
    }

    discoverLightControls(status11, sensors, log);
    ip = statusParts["StatusNET"]["IPAddress"].asString();
    wbDevice.set("ip", ip);
    statusParts.clear();
    return true;
}

void TasmotaDevice::applyState(const Json::Value& obj, CLog* log)
{
    if (!obj.isObject()) return;
    for(int i=0;i<relayCount;i++) {
        string controlName = string("K")+itoa(i+1);
        if (!wbDevice.controlExists(controlName)) continue;
        const string& powerName = wbDevice.getControl(controlName)->Source;
        string val = obj[powerName].asString();
        if (val.length()) {
            string value = val=="ON"?"1":"0";
            wbDevice.set(controlName, value);
            log->Printf(5, "Update %s", controlName.c_str());
        }
    }
    updateLightControls(obj);
}

void TasmotaDevice::applyResult(const Json::Value& obj, CLog* log)
{
    const string deviceName = wbDevice.getName();
    for(int i=0;i<relayCount;i++) {
        string wbCtl = "K"+itoa(i+1);
        if (!wbDevice.controlExists(wbCtl)) continue;
        const string& tsmCtl = wbDevice.getControl(wbCtl)->Source;
        if (obj.isMember(tsmCtl)) {
            bool power = obj[tsmCtl]=="ON";
            log->Printf(4, "Copy %s.%s to %s", deviceName.c_str(), tsmCtl.c_str(), wbCtl.c_str());
            wbDevice.set(wbCtl, power?"1":"0");
        }
    }

    for(int i=0;i<channelCount;i++) {
        string wbCtl = "C"+itoa(i+1);
        if (!wbDevice.controlExists(wbCtl)) continue;
        const string& tsmCtl = wbDevice.getControl(wbCtl)->Source;
        if (obj.isMember(tsmCtl)) {
            int val = obj[tsmCtl].asInt();
            log->Printf(4, "Copy %s.%s to %s", deviceName.c_str(), tsmCtl.c_str(), wbCtl.c_str());
            wbDevice.set(wbCtl, val);
        }
    }
    updateLightControls(obj);
}

void TasmotaDevice::discoverLightControls(const Json::Value& obj, const vector<CSensorType>& sensors, CLog* log)
{
    if (!obj.isObject()) return;

    // Reserve explicitly configured sensor IDs even before the first SENSOR message.
    const auto configuredSensor = [&sensors](const string& candidate) {
        return std::any_of(sensors.begin(), sensors.end(), [&candidate](const CSensorType& sensor) {
            return !sensor.dynamicName && sensor.name == candidate;
        });
    };
    for (const auto& control : lightControls) {
        const auto& value = obj[control.name];
        if (!value.isInt()) continue;
        if (wbDevice.controlExists(control.name) || configuredSensor(control.name)) {
            reportLightControlConflict(control.name, log);
            continue;
        }
        wbDevice.addControl(control.name, CWBControl::Range, false, control.name);
        wbDevice.enrichControl(control.name, "min", control.min);
        wbDevice.enrichControl(control.name, "max", control.max);
        wbDevice.set(control.name, value.asInt());
    }
}

void TasmotaDevice::updateLightControls(const Json::Value& obj)
{
    if (!obj.isObject()) return;
    for (const auto& control : lightControls) {
        const auto& value = obj[control.name];
        if (value.isInt() && isLightControl(control.name))
            wbDevice.set(control.name, value.asInt());
    }
}

bool TasmotaDevice::applyLightReply(const Json::Value& obj, CLog* log)
{
    if (!obj.isObject()) return false;
    for (const auto& control : lightControls) {
        if (obj[control.name].isInt() && isLightControl(control.name)) {
            applyState(obj, log);
            return true;
        }
    }
    return false;
}

bool TasmotaDevice::hasLightControls()
{
    for (const auto& control : lightControls) {
        if (isLightControl(control.name)) return true;
    }
    return false;
}

bool TasmotaDevice::isLightControl(const string& name)
{
    return (name == "Dimmer" || name == "CT") &&
        wbDevice.controlExists(name) && wbDevice.getControl(name)->Source == name;
}

void TasmotaDevice::reportLightControlConflict(const string& name, CLog* log)
{
    if (reportedLightConflicts.insert(name).second)
        log->Printf(0, "Control name conflict on %s/%s: sensor and Tasmota light control share an ID",
                    wbDevice.getName().c_str(), name.c_str());
}

bool TasmotaDevice::applyOpenTherm(const Json::Value& obj)
{
    bool needCreate = false;
    Json::Value obj_path;
    if (getByPath(obj, "OPENTHERM", obj_path)) {
        if (!isOpentherm) {
            isOpentherm = true;
            wbDevice.addControl("Central heating", CWBControl::Switch, false);
            wbDevice.addControl("Hot water",       CWBControl::Switch, true);
            wbDevice.addControl("Use diag",        CWBControl::Switch, true);
            wbDevice.addControl("CH target",       CWBControl::Range,  false);
            wbDevice.addControl("HW target",       CWBControl::Range,  false);
            wbDevice.enrichControl("CH target", "min", "5");
            wbDevice.enrichControl("HW target", "min", "5");
            wbDevice.enrichControl("CH target", "max", "60");
            wbDevice.enrichControl("HW target", "max", "60");
            needCreate = true;
        }

        if (getByPath(obj, "OPENTHERM/SLAVE/CH", obj_path))
            wbDevice.set("Central heating", bool(obj_path.asInt()));

        if (getByPath(obj, "OPENTHERM/settings", obj_path))
            wbDevice.set("Hot water", bool(obj_path.asInt()&2));

        if (getByPath(obj, "OPENTHERM/settings", obj_path))
            wbDevice.set("Use diag", bool(obj_path.asInt()&1));

        if (getByPath(obj, "OPENTHERM/BTMP/REQ", obj_path))
            wbDevice.set("CH target", obj_path.asInt());

        if (getByPath(obj, "OPENTHERM/HWTMP/REQ", obj_path))
            wbDevice.set("HW target", obj_path.asInt());
    }
    return needCreate;
}
