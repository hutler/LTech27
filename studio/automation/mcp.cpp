#include "asset_references.h"
#include <iostream>

namespace studio {
namespace {
constexpr char toolName[]="prefab_references";
constexpr char protocol[]="2025-11-25";
Json toolDefinition() {
    return {{"name",toolName},{"description","Find instances of a prefab in the saved maps of the open project."},
        {"inputSchema",{{"type","object"},{"properties",{{"assetId",{{"type","string"},{"description","Prefab asset GUID"}}}}},
            {"required",{"assetId"}},{"additionalProperties",false}}},
        {"annotations",{{"readOnlyHint",true},{"openWorldHint",false}}}};
}
void reply(const Json& id,const char* key,const Json& value) {
    std::cout<<Json{{"jsonrpc","2.0"},{"id",id},{key,value}}.dump()<<'\n'<<std::flush;
}
void error(const Json& id,int code,const std::string& message) {
    reply(id,"error",{{"code",code},{"message",message}});
}
}
void serveMcp(const fs::path& project) {
    enum class State { fresh,initializing,ready };
    auto state=State::fresh;
    std::string line;
    while (std::getline(std::cin,line)) {
        const auto msg=Json::parse(line,nullptr,false);
        if (msg.is_discarded()) {error(nullptr,-32700,"Parse error");continue;}
        if (!msg.is_object() || !msg.contains("method") || !msg["method"].is_string() ||
            !msg.contains("jsonrpc") || msg["jsonrpc"]!="2.0") {error(nullptr,-32600,"Invalid request");continue;}
        const auto method=msg["method"].get<std::string>();
        if (!msg.contains("id")) {
            if (method=="notifications/initialized" && state==State::initializing) state=State::ready;
            continue;
        }
        const auto& id=msg["id"];
        if (!id.is_number_integer() && !id.is_string()) {error(nullptr,-32600,"Invalid request ID");continue;}
        const auto params=msg.value("params",Json::object());
        if (!params.is_object()) {error(id,-32602,"Expected an object for params");continue;}
        if (method=="ping") {reply(id,"result",Json::object());continue;}
        if (method=="initialize" && state==State::fresh) {
            if (!params.contains("protocolVersion") || !params["protocolVersion"].is_string() ||
                !params.contains("clientInfo") || !params["clientInfo"].is_object() ||
                !params.contains("capabilities") || !params["capabilities"].is_object()) {
                error(id,-32602,"Missing initialization parameters");continue;
            }
            reply(id,"result",{{"protocolVersion",protocol},{"capabilities",{{"tools",Json::object()}}},
                {"serverInfo",{{"name","ltech-studio"},{"version","1.0"}}}});
            state=State::initializing;continue;
        }
        if (state!=State::ready) {error(id,-32600,"Initialize the session first");continue;}
        if (method=="tools/list") {reply(id,"result",{{"tools",Json::array({toolDefinition()})}});continue;}
        if (method!="tools/call") {error(id,-32601,"Method not found");continue;}
        if (!params.contains("name") || params["name"]!=toolName || !params.contains("arguments")) {
            error(id,-32602,"Unknown tool or missing arguments");continue;
        }
        const auto& args=params["arguments"];
        if (!args.is_object() || args.size()!=1 || !args.contains("assetId") || !args["assetId"].is_string()) {
            error(id,-32602,"Expected one string argument named assetId");continue;
        }
        try {
            auto report=savedPrefabReferences(project,args["assetId"].get<std::string>());
            reply(id,"result",{{"content",Json::array({{{"type","text"},{"text",report.dump()}}})},{"structuredContent",report}});
        } catch (const std::exception& e) {
            reply(id,"result",{{"isError",true},{"content",Json::array({{{"type","text"},{"text",e.what()}}})}});
        }
    }
}
}
