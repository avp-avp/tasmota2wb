#include "Settings.h"

CSensorType::CSensorType(const CConfigItem* cfg){
    path = cfg->getStr("path");
    name = cfg->getStr("dynamic_name", false);

    dynamicName = !name.empty();
    if (!dynamicName) name = cfg->getStr("name", false);

    type = CWBControl::getType(cfg->getStr("type"));
    units = cfg->getStr("units", false);
    order = cfg->getInt("order", false, -1);
    int defaultDecimals = (type == CWBControl::Temperature || type == CWBControl::RelativeHumidity) ? 1 : -1;
    decimals = cfg->getInt("decimals", false, defaultDecimals);
    if (order < -1 || decimals < -1 || decimals > 15)
        throw CHaException(CHaException::ErrBadParam, "Invalid sensor order/decimals: %s", path.c_str());
    if (!units.empty() && type != CWBControl::Generic && type != CWBControl::Range)
        throw CHaException(CHaException::ErrBadParam, "Sensor units require type value/range: %s", path.c_str());
}

Settings::Settings(CConfigItem config, const string& server)
    : host(server.empty() ? config.getStr("mqtt/host", false, "wirenboard") : server)
{
    CConfigItemList groupList;
    config.getList("mqtt/groups", groupList);
    for (auto group : groupList) groups.push_back(group->getStr(""));
    if (groups.empty()) groups.push_back("tasmotas");

    CConfigItemList sensorList;
    config.getList("general/sensors", sensorList);
    for (auto sensor : sensorList) sensors.emplace_back(sensor);
}
