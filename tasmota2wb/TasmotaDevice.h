#pragma once
#include <set>
#include "Settings.h"

struct TasmotaDevice {
    TasmotaDevice(const string& name, time_t now);
    void seen(time_t now);
    void applyState(const Json::Value& obj, CLog* log);
    void applyResult(const Json::Value& obj, CLog* log);
    bool collectStatus(const Json::Value& obj, const vector<CSensorType>& sensors, CLog* log);
    bool applyOpenTherm(const Json::Value& obj);
    bool applySensors(const Json::Value& obj, const vector<CSensorType>& rules, CLog* log);
    bool hasLightControls();
    bool applyLightReply(const Json::Value& obj, CLog* log);

    CWBDevice wbDevice;
    int relayCount = -1, channelCount = -1;
    bool isShutter = false, isOpentherm = false, pending = true;
    time_t lastMessage, lastStatusRequest = 0;
    string ip;
    map<string, Json::Value> sensorMetadata;
private:
    void discoverLightControls(const Json::Value& obj, const vector<CSensorType>& sensors, CLog* log);
    void updateLightControls(const Json::Value& obj);
    bool isLightControl(const string& name);
    void reportLightControlConflict(const string& name, CLog* log);
    std::set<string> reportedLightConflicts;
    Json::Value statusParts;
};
