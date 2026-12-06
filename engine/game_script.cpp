#include "game_script.h"
#include <windows.h>
#include <algorithm>
#include <cstdio>
#include <fstream>
#include <sstream>
#include <stdexcept>

namespace fs = std::filesystem;
namespace script {
namespace {
fs::path gameOverride;
struct Runtime {
    Runtime() {
        das_set_root(binaryDirectory().u8string().c_str());
        das_initialize();
    }
    ~Runtime() { das_shutdown(); }
};
template<class T, void (*Release)(T*)> using Handle = std::unique_ptr<T, decltype(Release)>;
bool matches(das_type_info* info, das_base_type type) {
    return info && das_type_info_get_type(info) == type && !das_type_info_get_dim_count(info) &&
           !(das_type_info_get_flags(info) & (DAS_TYPEINFO_FLAG_REF | DAS_TYPEINFO_FLAG_REF_TYPE));
}
}
fs::path binaryDirectory() {
    wchar_t path[32768];
    const auto n = GetModuleFileNameW(nullptr, path, 32768);
    if (!n || n == 32768) throw std::runtime_error("Cannot locate executable");
    return fs::path(path).parent_path();
}
fs::path gameDirectory() {
    return gameOverride.empty() ? binaryDirectory() / "scripts/librequake" : gameOverride;
}
void setGameDirectory(const fs::path& directory) { gameOverride = fs::absolute(directory); }

struct Module::Program {
    Handle<das_text_writer, das_text_release> output{das_text_make_printer(), das_text_release};
    Handle<das_module_group, das_modulegroup_release> modules{das_modulegroup_make(), das_modulegroup_release};
    Handle<das_file_access, das_fileaccess_release> files{das_fileaccess_make_default(), das_fileaccess_release};
    Handle<das_program, das_program_release> program{nullptr, das_program_release};
    Handle<das_context, das_context_release> ctx{nullptr, das_context_release};
    std::vector<das_function*> functions;

    Program(const fs::path& file, const std::map<fs::path, std::string>& sources, const std::vector<Export*>& exports, BindModules bind) {
        if (bind) bind(modules.get());
        const auto path = file.generic_u8string();
        for (const auto& [sourcePath, bytes] : sources) {
            const auto key = sourcePath.generic_u8string();
            das_fileaccess_introduce_file_n(files.get(), key.data(), key.size(), bytes.data(), bytes.size(), 1);
        }
        program.reset(das_program_compile_n(path.data(), path.size(), files.get(), output.get(), modules.get()));
        if (!das_program_err_count(program.get()))
            ctx.reset(das_context_make(das_program_context_stack_size(program.get())));
        if (!ctx || !das_program_simulate(program.get(), ctx.get(), output.get())) {
            char diagnostic[2048]{};
            if (das_program_err_count(program.get()))
                das_error_report_n(das_program_get_error(program.get(), 0), diagnostic, sizeof(diagnostic));
            throw std::runtime_error(path + ": " + diagnostic);
        }
        for (auto e : exports) {
            auto fn = das_context_find_function(ctx.get(), e->name);
            auto info = fn ? das_function_get_info(fn) : nullptr;
            if (!info || !matches(das_func_info_get_result(info), e->result) ||
                das_func_info_get_arg_count(info) != int(e->args.size()))
                throw std::runtime_error(std::string("Incompatible export: ") + e->name);
            for (int i = 0; i < int(e->args.size()); ++i)
                if (!matches(das_func_info_get_arg_type(info, i), e->args[i]))
                    throw std::runtime_error(std::string("Wrong argument type in ") + e->name);
            functions.push_back(fn);
        }
    }
};

Module::Module(fs::path file, std::initializer_list<Export*> exports, const char* label, std::string importDirectory, bool mountGameplay, BindModules bind)
    : bindModules_(bind), file_(fs::absolute(file)), exports_(exports), label_(label), importDirectory_(std::move(importDirectory)), mountGameplay_(mountGameplay) {
    static Runtime runtime;
    poll();
    for (size_t i = 0; i < exports_.size(); ++i) {
        exports_[i]->module = this;
        exports_[i]->index = i;
    }
}
Module::~Module() = default;
void Module::poll(const Migration& migrate) {
    try {
        std::map<fs::path, std::string> sources;
        const auto readSource = [&](const fs::path& path,const fs::path& key) {
            std::ifstream file(path, std::ios::binary);
            if (!file) throw std::runtime_error("Cannot read " + path.u8string());
            std::ostringstream bytes;
            bytes << file.rdbuf();
            if (file.bad()) throw std::runtime_error("Incomplete read of " + path.u8string());
            sources[key]=bytes.str();
        };
        if (!fs::exists(file_) && live_ && missing_) return;
        missing_ = !fs::exists(file_);
        readSource(file_,file_);
        const auto base=file_.parent_path();
        const auto mount=[&](const fs::path& dir,const std::string& subdir,bool recursive) {
            if (!fs::is_directory(dir)) return;
            for (fs::recursive_directory_iterator it(dir),end; it!=end; ++it) {
                if (!recursive) it.disable_recursion_pending();
                if (it->is_regular_file() && it->path().extension()==".das")
                    readSource(it->path(), base/subdir/it->path().lexically_relative(dir));
            }
        };
        if (mountGameplay_) {
            auto shared=binaryDirectory()/"scripts/gameplay";
            auto classes=shared/"classes";
            // --scripts can point directly at game/librequake/scripts in a source checkout.
            if (fs::is_directory(base.parent_path()/"gameplay") && fs::is_regular_file(base.parent_path().parent_path()/"gameplay/common/catalog.das")) {
                shared=base.parent_path().parent_path()/"gameplay";
                classes=base.parent_path()/"gameplay";
            }
            mount(shared/"common","common",true);
            mount(classes,importDirectory_,false);
        }
        mount(base/"common","common",true);
        if (!importDirectory_.empty()) {
            const auto directory=base/importDirectory_;
            mount(directory,importDirectory_,false);
            for (const auto& entry:sources) if (entry.first.parent_path()==directory) {
                const auto name=entry.first.stem().u8string();
                if (name.empty() || name.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_")!=name.npos ||
                    (name.front()>='0' && name.front()<='9')) throw std::runtime_error("Invalid class module filename: "+name);
                sources.at(file_)+="\nrequire ./"+importDirectory_+"/"+name+".das\n";
            }
        }
        if (live_ && sources == attempted_) return;
        attempted_ = std::move(sources);
        auto candidate = std::make_unique<Program>(file_, attempted_, exports_, bindModules_);
        if (migrate && live_) {
            auto restore = migrate();
            live_.swap(candidate);
            try { restore(); } catch (...) { live_.swap(candidate); throw; }
            previous_.reset();
        } else {
            previous_ = std::move(live_);
            live_ = std::move(candidate);
        }
        std::printf("Loaded %s script %s\n", label_, file_.u8string().c_str());
    } catch (const std::exception& e) {
        if (!live_) throw;
        std::fprintf(stderr, "%s script reload rejected: %s\n", label_, e.what());
    }
}
vec4f Module::invoke(size_t index, vec4f* args) {
    for (;;) {
        const auto result = das_context_eval_with_catch(live_->ctx.get(), live_->functions[index], args);
        const char* error = das_context_get_exception(live_->ctx.get());
        if (!error) return result;
        if (!previous_) throw std::runtime_error(file_.u8string() + ": " + error);
        // These bindings are pure decisions. Retrying them cannot duplicate a host-side action.
        std::fprintf(stderr, "%s script rolled back in %s: %s\n", label_, exports_[index]->name, error);
        live_ = std::move(previous_);
    }
}
}

