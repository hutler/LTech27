#include "stream_commands.h"
#include <utility>
namespace streaming {
namespace {
thread_local const Commands* current = nullptr;
const char* target(vec4f* args) { auto s=das_argument_string(args[0]); return s ? s : ""; }
vec4f load(das_context*,das_node*,vec4f* args) { return das_result_bool(current && current->load(target(args))); }
vec4f unload(das_context*,das_node*,vec4f* args) { return das_result_bool(current && current->unload(target(args))); }
vec4f state(das_context*,das_node*,vec4f* args) { return das_result_int(current ? current->state(target(args)) : -1); }
}
Scope::Scope(const Commands& commands) : previous(std::exchange(current,&commands)) {}
Scope::~Scope() { current=previous; }
void bindCommands(das_module_group* group) {
    constexpr char name[]="ltech_stream";
    auto* mod=das_module_find_n(name,sizeof(name)-1);
    if (!mod) {
        mod=das_module_create_n(name,sizeof(name)-1);
        auto add=[&](const char* n,das_interop_function* fn,const char* signature,unsigned effects) {
            das_module_bind_interop_function_n(mod,group,fn,n,strlen(n),n,strlen(n),effects,signature,strlen(signature));
        };
        add("load_submap",load,"b s",SIDEEFFECTS_modifyExternal);
        add("unload_submap",unload,"b s",SIDEEFFECTS_modifyExternal);
        add("submap_state",state,"i s",SIDEEFFECTS_accessExternal);
    }
    das_modulegroup_add_module(group,mod);
}
}
