#include "TasmotaDevice.h"
#include "JsonUtils.h"
#include <cmath>
#include <iomanip>
#include <locale>
#include <sstream>

bool CSensorType::formatValue(const Json::Value& value, string& result) const
{
    if (value.isObject() || value.isArray()) return false;
    if (value.isNull()) {
        result = "0";  // Preserve existing null handling.
    } else if (value.isBool()) {
        result = value.asBool() ? "1" : "0";
    } else if (value.isString()) {
        result = value.asString();
    } else if (value.isNumeric()) {
        if (!std::isfinite(value.asDouble())) return false;
        // Preserve integers (including uint64) before any double conversion.
        if (value.type() == Json::intValue || value.type() == Json::uintValue) {
            result = value.asString();
            if (decimals > 0) result += "." + string(decimals, '0');
        } else if (decimals >= 0) {
            std::ostringstream stream;
            stream.imbue(std::locale::classic());
            stream << std::fixed << std::setprecision(decimals) << value.asDouble();
            result = stream.str();
        } else {
            // JsonCpp serializes double directly, without libwb's float32 and
            // heuristic two-digit formatter. No implicit measurement rounding.
            result = value.asString();
        }
    } else return false;
    return true;
}

Json::Value CSensorType::metadata(int arrayIndex) const
{
    Json::Value meta(Json::objectValue);
    meta["type"] = CWBControl::getTypeName(type);
    meta["readonly"] = true;
    if (!units.empty()) meta["units"] = units;
    if (order >= 0) meta["order"] = order + arrayIndex;
    if (decimals >= 0 && type != CWBControl::Text && type != CWBControl::Switch && type != CWBControl::Alarm)
        meta["precision"] = std::pow(10.0, -decimals);
    return meta;
}

bool TasmotaDevice::applySensors(const Json::Value& obj, const vector<CSensorType>& rules, CLog* log)
{
    bool needCreate = false;
    for (const auto& sensor : rules) {
        Json::Value matched;
        if (!getByPath(obj, sensor.path, matched)) continue;
        string baseName = sensor.name;
        if (sensor.dynamicName) {
            Json::Value name;
            if (!getByPath(obj, sensor.name, name) || name.isArray() || name.isObject()) continue;
            baseName = name.asString();
            if (baseName.empty()) continue;
        }
        const int size = matched.isArray() ? matched.size() : 1;
        for (int i = 0; i < size; ++i) {
            string sensorName = baseName;
            // Only multi-element arrays have numbered channels in the legacy contract.
            if (size > 1) sensorName += itoa(i+1);
            const Json::Value& element = size > 1 ? matched[i] : matched;

            if (isLightControl(sensorName)) {
                reportLightControlConflict(sensorName, log);
                continue;
            }

            if(!wbDevice.controlExists(sensorName)) {
                wbDevice.addControl(sensorName, sensor.type, true);
                if (!sensor.units.empty() || sensor.order >= 0 || sensor.decimals >= 0)
                    sensorMetadata[sensorName] = sensor.metadata(i);
                needCreate = true;
            }

            // Keep libwb's legacy number formatting when no decimal precision applies.
            if (sensor.decimals < 0 &&
                (element.isDouble() || element.isConvertibleTo(Json::ValueType::realValue))) {
                wbDevice.set(sensorName, element.asDouble());
            } else {
                string value;
                if (sensor.formatValue(element, value))
                    wbDevice.set(sensorName, value);
            }
        }
    }
    return needCreate;
}
