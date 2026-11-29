#pragma once
#include "stdafx.h"
#include "../libs/libutils/ConfigItem.h"

Json::Value parseJson(const string& text);
bool getByPath(const Json::Value& src, const string& path, Json::Value& value);
