#pragma once
#include "brush_geometry.h"
#include <filesystem>
#include <optional>
#include <memory>
#include <string>
#include <vector>

struct EditorObject {
    std::string guid, name, type;
};

struct ViewRay {
    std::array<float,3> origin{}, direction{}, position{}, normal{};
    std::string object;
    bool hit = false, ready = false;
};

// Owns the scene and swap chain. The editor supplies its current native window.
class WickedViewport {
public:
    explicit WickedViewport(const std::filesystem::path& scene);
    ~WickedViewport();
    bool render(void* window);
    void detach();
    bool capture(const std::string& path);
    ViewRay ray(float u, float v, bool hitTest) const;
    std::array<float,2> project(const std::array<float,3>& world) const;
    void putBox(const std::string& id, const std::optional<BoxBounds>& box);
    void highlight(const std::string& id, int face);
    void showGrid(float spacing);
    float yaw() const;
    void turn(float horizontal, float vertical);
    void move(float right, float forward);
    const std::vector<EditorObject>& objects() const;
private:
    class Renderer;
    std::unique_ptr<Renderer> renderer_;
};

