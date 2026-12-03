#pragma once
#include "Settings.h"

struct TasmotaDevice {
    TasmotaDevice(const string& name, time_t now);
    void seen(time_t now);
    void applyState(const Json::Value& obj, CLog* log);
    void applyResult(const Json::Value& obj, CLog* log);
    bool collectStatus(const Json::Value& obj, CLog* log);
    bool applyOpenTherm(const Json::Value& obj);
    bool applySensors(const Json::Value& obj, const vector<CSensorType>& rules);

    CWBDevice wbDevice;
    int relayCount = -1, channelCount = -1;
    bool isShutter = false, isOpentherm = false, pending = true;
    time_t lastMessage, lastStatusRequest = 0;
    string ip;
    map<string, Json::Value> sensorMetadata;
private:
    void updateLightControls(const Json::Value& obj, bool discover = false);
    Json::Value statusParts;
};
