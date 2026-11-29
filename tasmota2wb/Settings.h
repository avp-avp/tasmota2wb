#pragma once
#include "stdafx.h"
#include "../libs/libutils/Config.h"
#include "../libs/libwb/WBDevice.h"

struct CSensorType {
    string path, name, units;
    bool dynamicName;
    CWBControl::ControlType type;
    int order, decimals;
    explicit CSensorType(const CConfigItem* cfg);
    bool formatValue(const Json::Value& value, string& result) const;
    Json::Value metadata(int arrayIndex) const;
};

struct Settings {
    explicit Settings(CConfigItem config, const string& server = "");
    string host;
    string_vector groups;
    vector<CSensorType> sensors;
};
