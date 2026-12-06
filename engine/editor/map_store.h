
#pragma once
#include "document_edits.h"
#include <filesystem>

namespace mapfile {
using Records = std::map<std::string,Json>;
struct Reference { std::string id, name, file; };
struct World { std::string id, startup; std::vector<Reference> segments; std::string stamp; std::string script; };
struct Segment { std::string id, name; Records records; std::string stamp; };
struct Write { std::string path; std::string expected, bytes; };
std::string guid();
std::string readBytes(const std::string& path);
std::string trim(const std::string& text);
bool samePath(const std::string& a, const std::string& b);
std::string resolve(const std::string& worldFile,const std::string& relative);
std::string digest(const std::string& bytes);
World readWorld(const std::string& path);
Segment readSegment(const std::string& path);
std::string encodeWorld(const World& world);
std::string encodeSegment(const std::string& id,const std::string& name,const Records& records);
// Validate all file revisions under their locks before publishing. The manifest is written last.
void publish(const std::vector<Write>& writes);
}

