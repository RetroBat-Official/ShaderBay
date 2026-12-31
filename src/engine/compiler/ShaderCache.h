/*
ShaderGC: slangp shader compiler for ShaderGlass
Copyright (C) 2021-2025 mausimus (mausimus.net)
https://github.com/mausimus/ShaderGlass
GNU General Public License v3.0

Changed for this project: the compiled shaders are files in a folder, see README.md.
*/

#pragma once

#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

// Compiled shaders (DXBC), found by their HLSL source. A failure only makes the compilation slower.
class ShaderCache
{
public:
    ShaderCache() = default; // disabled
    explicit ShaderCache(std::filesystem::path folder);

    // Empty if it is not in the cache.
    std::vector<uint8_t> Find(const std::string& source, const char* profile) const;
    void                 Add(const std::string& source, const char* profile, const std::vector<uint8_t>& code) const;

private:
    std::filesystem::path File(const std::string& source, const char* profile) const;

    std::filesystem::path m_folder;
};
