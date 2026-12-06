#pragma once
#include "game_script.h"
namespace streaming {
struct Commands {
    std::function<bool(const char*)> load, unload;
    std::function<int(const char*)> state;
};
void bindCommands(das_module_group*);
class Scope {
public:
    explicit Scope(const Commands& commands);
    ~Scope();
    Scope(const Scope&) = delete;
private:
    const Commands* previous;
};
}
