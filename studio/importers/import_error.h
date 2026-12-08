#pragma once
#include <stdexcept>
#include <string>
inline void studioImportError(const std::string& message,const std::string&) {throw std::runtime_error(message);}
