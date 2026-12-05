#pragma once
#include "episode_host.h"
#include <optional>

namespace episode {
class Server {
  public:
    Server(Campaign&, const std::string& address);
    ~Server();
    void step();
    unsigned port() const;
    size_t clients() const;

  private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};
class Remote {
  public:
    explicit Remote(const std::string& address);
    ~Remote();
    void update(Input input);
    const Frame* view() const;

  private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};
} // namespace episode
