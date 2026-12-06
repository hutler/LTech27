#include "submap_stream.h"
#include "json.hpp"
#include <chrono>
#include <cstdio>
#include <fstream>
#include <future>
#include <set>
#include <sstream>
#include <thread>

int main(int argc,char** argv) {
    using namespace std::chrono;
    if (argc!=2) return 2;
    try {
        std::promise<void> entered,release;
        auto started=entered.get_future();
        auto gate=release.get_future().share();
        const auto caller=std::this_thread::get_id();
        streaming::World world(std::filesystem::u8path(argv[1]),[&](const auto& file)->std::unique_ptr<std::istream> {
            auto input=std::make_unique<std::ifstream>(file,std::ios::binary);
            if (file.extension()!=".ltsegment") return input;
            if (caller==std::this_thread::get_id()) throw std::runtime_error("I/O on simulation thread");
            auto data=nlohmann::json::parse(*input);
            if (data.at("name")!="West") return std::make_unique<std::istringstream>(data.dump());
            entered.set_value(); gate.wait();
            const auto brush=data.at("records").at("e67ca9c8-4cf5-4851-a2a9-52108518c423");
            for (int i=0;i<96;++i) data["records"][std::to_string(i)]=brush;
            return std::make_unique<std::istringstream>(data.dump());
        });
        struct Release { std::promise<void>* gate; ~Release(){if(gate) gate->set_value();} } guard{&release};
        world.request("West",true);
        std::set<std::string> visible;
        int changes=0;
        auto tick=[&] {
            changes=0;
            world.tick([&](const auto& o){visible.insert(o.guid);++changes;},
                       [&](const auto& o){visible.erase(o.guid);++changes;});
            if (changes>32) throw std::runtime_error("Unbounded streaming work in one tick");
        };
        tick();
        if (started.wait_for(seconds(5))!=std::future_status::ready) throw std::runtime_error("Worker never started");
        for (int i=0;i<64;++i) tick();
        if (world.state("West")!=1 || !visible.empty()) throw std::runtime_error("Premature installation");
        release.set_value(); guard.gate=nullptr;
        auto pump=[&](int state){
            const auto until=steady_clock::now()+seconds(5);
            while(world.state("West")!=state && steady_clock::now()<until){tick();std::this_thread::yield();}
            if(world.state("West")!=state) throw std::runtime_error("Streaming timeout");
        };
        pump(2);
        if (visible.size()!=97 || world.ready().size()!=1) throw std::runtime_error("Incomplete segment");
        auto different=world.ready();
        different.begin()->second="incompatible";
        world.follow(different);
        bool mismatch=false;
        try { tick(); } catch (const std::runtime_error& e) {
            mismatch=std::string(e.what()).find("contents differ")!=std::string::npos;
        }
        if (!mismatch || changes) throw std::runtime_error("Accepted a different peer revision");
        world.follow({}); pump(0);
        if (!visible.empty() || !world.ready().empty()) throw std::runtime_error("Unload left stale objects");
        std::puts("64 simulation ticks during blocked I/O; 97 records admitted and removed in bounded batches.");
    } catch (const std::exception& e) {std::fprintf(stderr,"%s\n",e.what());return 1;}
}
