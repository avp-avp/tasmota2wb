#include <algorithm>
#include <cmath>
#include <iostream>
#include <set>
#include <stdexcept>
#include "Bridge.h"
#include "JsonUtils.h"

#define CHECK(expr) do { if (!(expr)) throw std::runtime_error(string(__func__) + \
    " at line " + std::to_string(__LINE__) + ": " #expr); } while (false)

struct Message {
    string topic, payload;
    bool retain;
};

struct RecordingTransport : IMqttTransport {
    vector<Message> published;
    string_vector subscriptions;
    string_map retainedValues;

    void publish(const string& topic, const string& value, bool retain) override {
        published.push_back({topic, value, retain});
        if (retain) {
            if (value.empty()) retainedValues.erase(topic);
            else retainedValues[topic] = value;
        }
    }
    void subscribe(const string& topic) override { subscriptions.push_back(topic); }

    string retained(const string& topic) const {
        return retainedValues.at(topic);
    }
};

static const string controls = "/devices/fixture/controls/";

struct Fixture {
    RecordingTransport mqtt;
    time_t now = 1711111111;
    Bridge bridge;

    explicit Fixture(const Settings& settings)
        : bridge(settings, mqtt, CLog::GetLog("nul"), [this] { return now; }) {
        bridge.onConnect();
    }

    void tele(const string& kind, const string& payload) {
        bridge.onMessage("tele/fixture/"+kind, payload);
    }
    void stat(const string& kind, const string& payload) {
        bridge.onMessage("stat/fixture/"+kind, payload);
    }
    string value(const string& control) const { return mqtt.retained(controls+control); }

    void discover(bool shutter = false, const string& status = R"({"StatusSTS":{"POWER":"OFF","Channel":12}})") {
        tele("LWT", "Online");
        if (shutter) stat("RESULT", R"({"SetOption80":"ON"})");
        stat("STATUS", R"({"Status":{"FriendlyName":["Fixture"]}})");
        stat("STATUS11", shutter ? R"({"StatusSTS":{"POWER1":"OFF","POWER2":"ON"}})"
                                 : status);
        if (!shutter) stat("RESULT", R"({"SetOption80":"OFF"})");
        CHECK(mqtt.subscriptions.size() == 3);
        stat("STATUS5", R"({"StatusNET":{"IPAddress":"192.0.2.10"}})");
        CHECK(mqtt.subscriptions.back() == controls+"+/on");
    }

    void command(const string& control, const string& data,
                 const vector<std::pair<string,string>>& expected) {
        mqtt.published.clear();
        bridge.onMessage(controls+control+"/on", data);
        CHECK(mqtt.published.size() == expected.size());
        for (size_t i = 0; i < expected.size(); ++i) {
            CHECK(mqtt.published[i].topic == "cmnd/fixture/"+expected[i].first);
            CHECK(mqtt.published[i].payload == expected[i].second);
            CHECK(!mqtt.published[i].retain);
        }
    }
};

static Settings settings(const string& json = "{}") { return Settings(CConfigItem(parseJson(json))); }

static void discoveryAndCommands()
{
    Fixture f(settings());
    CHECK(f.mqtt.subscriptions == string_vector({"/devices/tasmota/controls/+/on","tele/#","stat/#"}));
    f.discover();
    CHECK(f.value("lastSeen") == "1711111111");
    CHECK(f.value("lastSeen/meta/type") == "value");
    CHECK(f.value("lastSeen/meta/readonly") == "1");
    CHECK(f.value("K1") == "0");
    f.tele("STATE", R"({"POWER":"ON"})");
    CHECK(f.value("K1") == "1");
    f.stat("RESULT", R"({"POWER":"OFF","Channel":55})");
    CHECK(f.value("K1") == "0");
    CHECK(f.value("C1") == "55");
    f.command("K1","1",{{"POWER","1"}});
    f.command("C1","35",{{"Channel","35"}});
    f.command("K2","1",{});
    f.command("C2","35",{});
    f.command("Up","1",{});
    Fixture dimmer(settings());
    dimmer.discover(false, R"({"StatusSTS":{"POWER":"ON","Channel1":12,"Channel2":23}})");
    CHECK(dimmer.value("C1") == "12");
    CHECK(dimmer.value("C2") == "23");
    dimmer.stat("RESULT", R"({"Channel2":34})");
    CHECK(dimmer.value("C1") == "12");
    CHECK(dimmer.value("C2") == "34");
    dimmer.command("C2","45",{{"Channel2","45"}});
    f.tele("SENSOR", R"({"OPENTHERM":{"SLAVE":{"CH":1},"settings":3,"BTMP":{"REQ":38},"HWTMP":{"REQ":42}}})");
    CHECK(f.value("Central heating") == "1");
    CHECK(f.value("Hot water/meta/readonly") == "1");
    CHECK(f.value("Use diag") == "1");
    CHECK(f.value("CH target") == "38");
    CHECK(f.value("HW target") == "42");
    f.command("CH target","37",{{"ot_tboiler","37"}});
    f.command("HW target","46",{{"ot_twater","46"}});
    f.command("Central heating","0",{{"ot_ch","0"}});
    f.command("Hot water","0",{});
    Fixture shutter(settings());
    shutter.discover(true);
    CHECK(shutter.value("Up/meta/type") == "pushbutton");
    shutter.command("K1","1",{});
    shutter.command("Down","1",{{"POWER1","0"},{"POWER2","1"}});
    shutter.command("Up","1",{{"POWER2","0"},{"POWER1","1"}});
    shutter.command("Stop","1",{{"POWER2","0"},{"POWER1","0"}});
}

static void startupStatusBurst()
{
    // A sensor-only node and a six-relay node answer the same startup queries.
    Fixture f(settings());
    const string sensor = "sensor-fixture";
    f.tele("LWT", "Online");
    f.bridge.onMessage("tele/"+sensor+"/LWT", "Online");
    for (const string name : {string("fixture"), sensor}) {
        const string prefix = "stat/"+name+"/";
        f.bridge.onMessage(prefix+"STATUS", R"({"Status":{"FriendlyName":["Fixture"]}})");
        f.bridge.onMessage(prefix+"STATUS1", R"({"StatusPRM":{}})");
        f.bridge.onMessage(prefix+"STATUS5", R"({"StatusNET":{"IPAddress":"192.0.2.11"}})");
        f.bridge.onMessage(prefix+"STATUS10", R"({"StatusSNS":{"Temperature":15}})");
    }
    f.stat("STATUS11", R"({"StatusSTS":{"POWER1":"ON","POWER2":"OFF","POWER3":"ON","POWER4":"OFF","POWER5":"ON","POWER6":"OFF"}})");
    f.stat("STATUS13", R"({"StatusSHT":{}})");
    f.bridge.onMessage("stat/"+sensor+"/STATUS11", R"({"StatusSTS":{"Wifi":{}}})");
    CHECK(f.mqtt.subscriptions.size() == 3);
    f.bridge.onMessage("stat/"+sensor+"/RESULT", R"({"SetOption80":"OFF"})");
    CHECK(f.mqtt.subscriptions.back() == "/devices/"+sensor+"/controls/+/on");
    CHECK(f.mqtt.subscriptions.size() == 4);
    f.stat("RESULT", R"({"SetOption80":"OFF"})");
    CHECK(f.mqtt.subscriptions.back() == controls+"+/on");
    CHECK(f.mqtt.subscriptions.size() == 5);
    CHECK(f.value("K1") == "1");
    CHECK(f.value("K4") == "0");
    CHECK(f.value("K5") == "1");
    f.bridge.onMessage("tele/"+sensor+"/STATE", R"({"Wifi":{}})");
    CHECK(f.mqtt.retained("/devices/"+sensor+"/controls/lastSeen") == std::to_string(f.now));
    for (const auto& m : f.mqtt.published)
        CHECK(m.topic.find("/devices/"+sensor+"/controls/K") != 0);
    f.command("K5","0",{{"POWER5","0"}});
    f.command("K6","1",{{"POWER6","1"}});
}

static void availability()
{
    Fixture f(settings());
    f.tele("LWT","Online");
    auto requests = [&]() {
        return std::count_if(f.mqtt.published.begin(), f.mqtt.published.end(),
            [](const Message& m) { return m.topic == "cmnd/fixture/Status" && m.payload == "0" && !m.retain; });
    };
    CHECK(requests() == 1);
    CHECK(f.mqtt.published.back().topic == "cmnd/fixture/SetOption80");
    CHECK(f.mqtt.published.back().payload.empty());
    CHECK(!f.mqtt.published.back().retain);
    f.now += 60;
    f.tele("INFO1","{}");
    CHECK(requests() == 1);
    ++f.now;
    f.tele("INFO1","{}");
    CHECK(requests() == 2);
    Fixture ready(settings());
    ready.discover();
    ready.now += 300;
    ready.bridge.onIdle();
    CHECK(ready.value("ip") == "192.0.2.10");
    ready.now += 10;
    ready.bridge.onIdle();
    CHECK(ready.value("ip") == "Offline");
    ready.tele("LWT","Online");
    CHECK(ready.value("ip") == "192.0.2.10");
    CHECK(ready.value("lastSeen") == std::to_string(ready.now));
    CHECK(ready.mqtt.published.back().topic == "cmnd/fixture/status");
    ready.tele("LWT","Offline");
    CHECK(ready.value("ip") == "Offline");
    ready.mqtt.retainedValues.clear();
    ready.bridge.onConnect();
    CHECK(ready.value("K1/meta/type") == "switch");
    CHECK(ready.value("lastSeen/meta/readonly") == "1");
    CHECK(ready.value("ip") == "Offline");
    CHECK(ready.mqtt.subscriptions[4] == controls+"+/on");
}

static void settingsAndSensors()
{
    CHECK(settings().host == "wirenboard");
    CHECK(settings().groups == string_vector({"tasmotas"}));
    CHECK(settings(R"({"mqtt":{"host":"localhost","groups":["alpha","beta"]}})").groups == string_vector({"alpha","beta"}));
    Json::Value leaf;
    CHECK(getByPath(parseJson(R"({"a":{"b":12}})"),"a/b",leaf));
    CHECK(leaf.asInt() == 12);
    CHECK(!getByPath(Json::Value(),"missing",leaf));
    for (const string bad : {R"("decimals":16)",R"("order":-2)",R"("units":"A")"}) {
        bool threw = false;
        try { settings(R"({"general":{"sensors":[{"type":"temperature","path":"x",)"+bad+"}]}}"); }
        catch (CHaException&) { threw = true; }
        CHECK(threw);
    }
    Fixture f(settings(R"({"general":{"sensors":[
        {"path":"x/t","type":"temperature","dynamic_name":"x/id"},
        {"path":"x/h","type":"rel_humidity","name":"h"},
        {"path":"x/whole","type":"temperature","decimals":0,"name":"whole"},
        {"path":"x/legacy","type":"value","name":"legacy"},
        {"path":"x/one","type":"value","name":"one","decimals":2}
    ]}})"));
    f.discover();
    f.tele("SENSOR", R"({"x":{"t":12.349999999,"id":"probe","h":66.789,"whole":21.67,"legacy":5.6789,"one":[7]}})");
    CHECK(f.value("probe") == "12.3");
    CHECK(f.value("h") == "66.8");
    CHECK(f.value("whole") == "22");
    CHECK(f.value("legacy") == "5.68");
    CHECK(f.mqtt.retainedValues.count(controls+"one") == 0);
    CHECK(std::any_of(f.mqtt.published.begin(), f.mqtt.published.end(), [](const Message& m) {
        return m.topic == controls+"one" && m.payload.empty() && m.retain;
    }));
    f.tele("SENSOR", R"({"x":{"t":18,"h":42}})");
    CHECK(f.value("h") == "42.0");
    f.tele("SENSOR", R"({"x":{"t":19,"id":"","h":41}})");
    CHECK(f.value("h") == "41.0");
    CHECK(f.mqtt.retainedValues.count(controls+"/meta/type") == 0);
    f.tele("SENSOR", R"({"x":{"t":null,"id":"probe"}})");
    CHECK(f.value("probe") == "0");
    f.tele("SENSOR", "broken-json");
    f.tele("SENSOR", R"({"x":{"h":12.34}})");
    CHECK(f.value("h") == "12.3");
    f.mqtt.published.clear();
    for (const string topic : {"tele","tele/unknown/STATE","stat/unknown/RESULT","/devices/tasmota","/devices/fixture/other/K1/on"})
        f.bridge.onMessage(topic,"{}");
    CHECK(f.mqtt.published.empty());
}

static void mirtek()
{
    CConfig config;
    config.Load(DEFAULT_CONFIG);
    Fixture f(Settings(config.getRoot()));
    f.discover();
    f.mqtt.published.clear();
    f.tele("SENSOR", R"({"Mirtek":{
        "Energy":{"Total":9876543.21,"TariffSum":777.77,"T1":444.44,"T2":333.33,"T3":7,"T4":8,"KU":1,"KI":2},
        "Instant":{"Power":123,"ReactivePower":45,"PowerFactor":0.987,"Frequency":49.91,
                   "Voltage":[231.23,229.11,228.99],"Current":[1.111,2.222,3.333]},
        "AgeSeconds":{"energy":11,"instant":22},"Busy":true,"Address":"fixture"
    }})");

    struct Expected { string name, value, units; int order; double precision; };
    const Expected channels[] = {
        {"Total","9876543.21","kWh",10,.01},{"Tariff Sum","777.77","kWh",20,.01},
        {"T1","444.44","kWh",30,.01},{"T2","333.33","kWh",40,.01},
        {"Power","123","W",50,1},{"Reactive Power","45","var",60,1},
        {"Power Factor","0.987","",70,.001},{"Frequency","49.91","Hz",80,.01},
        {"Voltage L1","231.23","V",90,.01},{"Voltage L2","229.11","V",91,.01},{"Voltage L3","228.99","V",92,.01},
        {"Current L1","1.111","A",100,.001},{"Current L2","2.222","A",101,.001},{"Current L3","3.333","A",102,.001},
        {"Voltage Ratio","1","",110,1},{"Current Ratio","2","",120,1},
        {"Energy Age","11","s",130,1},{"Instant Age","22","s",140,1},{"Polling","1","",150,0}
    };
    std::set<string> expectedNames = {"C1","K1","ip","lastSeen"};
    for (const auto& ch : channels) {
        expectedNames.insert(ch.name);
        CHECK(f.value(ch.name) == ch.value);
        auto meta = parseJson(f.value(ch.name+"/meta"));
        CHECK(meta["readonly"].asBool());
        CHECK(meta["order"].asInt() == ch.order);
        CHECK(f.value(ch.name+"/meta/order") == std::to_string(ch.order));
        CHECK(meta["type"].asString() == (ch.name == "Polling" ? "switch" : "value"));
        CHECK(meta.isMember("units") == !ch.units.empty());
        CHECK(meta["units"].asString() == ch.units);
        CHECK(meta.isMember("precision") == (ch.precision > 0));
        if (ch.precision) CHECK(std::abs(meta["precision"].asDouble() - ch.precision) < 1e-12);
    }
    std::set<string> names;
    for (const auto& m : f.mqtt.published) {
        if (m.topic.find(controls) != 0) continue;
        string name = m.topic.substr(controls.size());
        if (name.find('/') == string::npos) names.insert(name);
    }
    CHECK(names == expectedNames);

    const auto beforeReconnect = f.mqtt.retainedValues;
    f.mqtt.retainedValues.clear();
    f.bridge.onConnect();
    CHECK(f.mqtt.retainedValues == beforeReconnect);
}

static void configuredLightControlCollision(bool sensorFirst)
{
    Fixture f(settings(R"({"general":{"sensors":[
        {"path":"Probe/Temperature","name":"CT","type":"temperature"},
        {"path":"Probe/Other","name":"Dimmer","type":"value"}
    ]}})"));
    f.tele("LWT", "Online");
    if (sensorFirst) f.tele("SENSOR", R"({"Probe":{"Temperature":23,"Other":42}})");
    f.stat("STATUS", R"({"Status":{"FriendlyName":["Fixture"]}})");
    f.stat("STATUS11", R"({"StatusSTS":{"POWER":"ON","Dimmer":60,"CT":300,"Channel":[80,10]}})");
    f.stat("STATUS5", R"({"StatusNET":{"IPAddress":"192.0.2.10"}})");
    f.stat("SETOPTION", R"({"SetOption80":"OFF"})");
    CHECK(f.mqtt.subscriptions.back() == controls+"+/on");
    if (!sensorFirst) {
        CHECK(f.mqtt.retainedValues.count(controls+"CT") == 0);
        CHECK(f.mqtt.retainedValues.count(controls+"Dimmer") == 0);
        f.tele("SENSOR", R"({"Probe":{"Temperature":23,"Other":42}})");
    }
    f.stat("WHITE", R"({"Dimmer":30,"CT":310})");
    f.stat("DIMMER", R"({"Dimmer":31,"CT":311})");
    f.stat("CT", R"({"CT":312})");
    f.stat("RESULT", R"({"Dimmer":32,"CT":313})");
    f.tele("STATE", R"({"Dimmer":33,"CT":314})");
    CHECK(f.value("CT") == "23.0");
    CHECK(f.value("CT/meta/type") == "temperature");
    CHECK(f.value("CT/meta/readonly") == "1");
    CHECK(f.value("Dimmer") == "42");
    CHECK(f.value("Dimmer/meta/readonly") == "1");
    CHECK(f.mqtt.retainedValues.count(controls+"LightCT") == 0);
    CHECK(f.mqtt.retainedValues.count(controls+"LightDimmer") == 0);
    f.command("CT", "310", {});
    f.command("Dimmer", "30", {});
}

static void dynamicLightControlCollision(bool sensorFirst)
{
    Fixture f(settings(R"({"general":{"sensors":[
        {"path":"Probe/Temperature","dynamic_name":"Probe/Id","type":"temperature"}
    ]}})"));
    if (sensorFirst) {
        f.tele("LWT", "Online");
        f.tele("SENSOR", R"({"Probe":{"Temperature":23,"Id":"CT"}})");
    }
    f.discover(false, R"({"StatusSTS":{"POWER":"ON","Dimmer":60,"CT":300}})");
    f.tele("SENSOR", R"({"Probe":{"Temperature":24,"Id":"CT"}})");
    f.stat("WHITE", R"({"CT":310,"Dimmer":30})");
    CHECK(f.value("Dimmer") == "30");
    CHECK(f.mqtt.retainedValues.count(controls+"CT (sensor)") == 0);
    CHECK(f.mqtt.retainedValues.count(controls+"LightCT") == 0);
    if (sensorFirst) {
        CHECK(f.value("CT") == "24.0");
        CHECK(f.value("CT/meta/type") == "temperature");
        f.command("CT", "320", {});
    } else {
        CHECK(f.value("CT") == "310");
        CHECK(f.value("CT/meta/type") == "range");
        f.tele("SENSOR", R"({"Probe":{"Temperature":25,"Id":"CT"}})");
        CHECK(f.value("CT") == "310");
        f.command("CT", "320", {{"CT","320"}});
    }
}

static void commandSpecificFeedback()
{
    Fixture f(settings());
    f.tele("LWT", "Online");
    f.stat("STATUS", R"({"Status":{"FriendlyName":["Fixture"]}})");
    f.stat("STATUS11", R"({"StatusSTS":{"POWER":"ON","Dimmer":60,"CT":300,"Channel":[80,10]}})");
    f.stat("STATUS5", R"({"StatusNET":{"IPAddress":"192.0.2.10"}})");
    f.stat("SETOPTION", R"({"SetOption80":"OFF"})");
    CHECK(f.mqtt.subscriptions.back() == controls+"+/on");
    CHECK(f.value("Dimmer") == "60");
    CHECK(f.value("CT") == "300");
    CHECK(f.value("Dimmer/meta/max") == "100");
    CHECK(f.value("CT/meta/min") == "153");
    CHECK(f.value("CT/meta/max") == "500");
    CHECK(f.mqtt.retainedValues.count(controls+"C1") == 0);
    f.command("Dimmer", "30", {{"Dimmer","30"}});
    f.command("CT", "310", {{"CT","310"}});
    f.stat("WHITE", R"(  {"POWER":"OFF","Dimmer":30,"CT":310,"White":30})");
    CHECK(f.value("K1") == "0");
    CHECK(f.value("CT") == "310");
    CHECK(f.value("Dimmer") == "30");
    f.stat("DIMMER", R"({"POWER":"ON","Dimmer":35})");
    CHECK(f.value("K1") == "1");
    f.stat("CT", R"({"POWER":"OFF","CT":320})");
    CHECK(f.value("K1") == "0");
    f.stat("STATUS11", R"({"StatusSTS":{"POWER":"ON","Dimmer":40}})");
    CHECK(f.value("K1") == "1");
    f.stat("COLOR", R"({"Dimmer":25,"CT":330})");
    CHECK(f.value("Dimmer") == "25");
    CHECK(f.value("CT") == "330");
    f.stat("POWER", "OFF");
    f.stat("UNRELATED", R"({"POWER":"OFF","Dimmer":"not a number"})");
    CHECK(f.value("K1") == "1");
    CHECK(f.value("Dimmer") == "25");
}

int main()
{
    try {
        discoveryAndCommands();
        commandSpecificFeedback();
        configuredLightControlCollision(true);
        configuredLightControlCollision(false);
        dynamicLightControlCollision(true);
        dynamicLightControlCollision(false);
        startupStatusBurst();
        availability();
        settingsAndSensors();
        mirtek();
    } catch (const std::exception& error) {
        std::cerr << error.what() << std::endl;
        return 1;
    }
}
