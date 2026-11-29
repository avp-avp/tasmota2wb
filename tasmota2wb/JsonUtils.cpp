#include "JsonUtils.h"
#include <sstream>

Json::Value parseJson(const string& text)
{
    std::istringstream stream(text);
    Json::Value result;
    stream >> result;
    return result;
}

bool getByPath(const Json::Value& src, const string& path, Json::Value& result)
{
    string_vector keys;
    SplitString(path, '/', keys);
    const Json::Value* value = &src;
    for (const auto& key : keys) {
        if (!value->isMember(key)) {
            result = Json::Value();
            return false;
        }
        value = &(*value)[key];
    }
    result = *value;
    return true;
}
