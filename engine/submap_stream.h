#pragma once
#include <array>
#include <filesystem>
#include <functional>
#include <istream>
#include <map>
#include <memory>
#include <string>

namespace streaming {
struct Object {
    enum Kind { Brush, Trigger } kind;
    std::string guid, name, target;
    std::array<float,3> low, high;
};
using Revisions = std::map<std::string,std::string>;
class World {
public:
    using OpenFile = std::function<std::unique_ptr<std::istream>(const std::filesystem::path&)>;
    explicit World(const std::filesystem::path& manifest, OpenFile openFile = {});
    ~World();
    World(const World&)=delete;
    const std::string& id() const;
    const std::string& startup() const;
    const std::filesystem::path& scriptFile() const;
    int state(const std::string& key) const;
    bool request(const std::string& nameOrGuid, bool wanted);
    void follow(const Revisions& authoritative);
    void tick(const std::function<void(const Object&)>& add, const std::function<void(const Object&)>& remove);
    const Revisions& ready() const;
private:
    struct Impl;
    std::unique_ptr<Impl> impl;
};
}
