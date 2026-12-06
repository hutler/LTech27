#pragma once
#include "../document_edits.h"
#include <filesystem>

namespace editor {
// Win32 widgets use UTF-16. Document identifiers and labels use UTF-8.
inline std::wstring wide(const std::string& value) { return std::filesystem::u8path(value).wstring(); }
inline std::string utf8(const std::wstring& value) { return std::filesystem::path(value).u8string(); }
inline std::string textField(const Json& record,const char* key,const std::string& fallback={}) {
    auto it=record.find(key);
    return it!=record.end() && it->is_string() ? it->get<std::string>() : fallback;
}
}
