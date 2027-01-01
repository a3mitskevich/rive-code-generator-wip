#pragma once

#include <string>
#include <string_view>

// Lowercase hexadecimal digest of the exact input bytes.
std::string sha256(std::string_view input);
