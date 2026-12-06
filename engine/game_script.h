#pragma once
#include <daScriptC.h>
#include <array>
#include <functional>
#include <cstring>
#include <filesystem>
#include <initializer_list>
#include <memory>
#include <map>
#include <string>
#include <type_traits>
#include <vector>

namespace script {
using Int2 = std::array<int, 2>;
using Int3 = std::array<int, 3>;
using Int4 = std::array<int, 4>;
using Float2 = std::array<float, 2>;
using Float3 = std::array<float, 3>;
using Float4 = std::array<float, 4>;
template<class T> struct Type;
template<> struct Type<int> { static constexpr auto id = DAS_TYPE_INT; };
template<> struct Type<unsigned> { static constexpr auto id = DAS_TYPE_UINT; };
template<> struct Type<bool> { static constexpr auto id = DAS_TYPE_BOOL; };
template<> struct Type<float> { static constexpr auto id = DAS_TYPE_FLOAT; };
template<> struct Type<std::string> { static constexpr auto id = DAS_TYPE_STRING; };
template<> struct Type<const char*> { static constexpr auto id = DAS_TYPE_STRING; };
template<> struct Type<Int2> { static constexpr auto id = DAS_TYPE_INT2; };
template<> struct Type<Int3> { static constexpr auto id = DAS_TYPE_INT3; };
template<> struct Type<Int4> { static constexpr auto id = DAS_TYPE_INT4; };
template<> struct Type<Float2> { static constexpr auto id = DAS_TYPE_FLOAT2; };
template<> struct Type<Float3> { static constexpr auto id = DAS_TYPE_FLOAT3; };
template<> struct Type<Float4> { static constexpr auto id = DAS_TYPE_FLOAT4; };

class Module;
struct Export {
    const char* name;
    das_base_type result;
    std::vector<das_base_type> args;
    Module* module = nullptr;
    size_t index = 0;
};

std::filesystem::path binaryDirectory();
std::filesystem::path gameDirectory();
void setGameDirectory(const std::filesystem::path& directory);

// Each module owns its interpreter, bound exports and script globals.
class Module {
public:
    using BindModules = void(*)(das_module_group*);
    Module(std::filesystem::path file, std::initializer_list<Export*> exports, const char* label,
           std::string importDirectory = {}, bool mountGameplay = false, BindModules bindModules = nullptr);
    ~Module();
    Module(const Module&) = delete;
    // Stateful modules capture the old world and restore it into a validated candidate before publication.
    using Migration = std::function<std::function<void()>()>;
    void poll(const Migration& migrate = {});
    vec4f invoke(size_t index, vec4f* args);
private:
    struct Program;
    BindModules bindModules_;
    std::filesystem::path file_;
    std::vector<Export*> exports_;
    const char* label_;
    std::string importDirectory_;
    std::map<std::filesystem::path, std::string> attempted_;
    bool missing_ = false, mountGameplay_=false;
    std::unique_ptr<Program> live_, previous_;
};

template<class T> vec4f pack(T value) {
    static_assert(std::is_trivially_copyable_v<T> && sizeof(T) <= sizeof(vec4f));
    vec4f reg{};
    std::memcpy(&reg, &value, sizeof(value));
    return reg;
}
template<class R, class... Args> struct Function final : Export {
    explicit Function(const char* name) : Export{name, Type<R>::id, {Type<Args>::id...}} {}
    R operator()(Args... values) const {
        std::array<vec4f, sizeof...(Args)> args{pack(values)...};
        const auto reg = module->invoke(index, args.data());
        if constexpr (std::is_same_v<R, bool>) return das_argument_bool(reg) != 0;
        else if constexpr (std::is_same_v<R, std::string>) {
            const char* text = das_argument_string(reg);
            return text ? text : "";
        } else {
            R value{};
            std::memcpy(&value, &reg, sizeof(value));
            return value;
        }
    }
};
}

