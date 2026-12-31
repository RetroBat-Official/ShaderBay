/*
ShaderGC: slangp shader compiler for ShaderGlass
Copyright (C) 2021-2025 mausimus (mausimus.net)
https://github.com/mausimus/ShaderGlass
GNU General Public License v3.0

Changed for this project: the compiled shaders are files in a folder, see README.md.
*/

#include "pch.h"

#include "ShaderCache.h"
#include "sha256.h"

// No Windows header here: sha256.h defines some of the same names.
#include <process.h>

#include <format>
#include <fstream>

namespace
{
// Change it when the compiler (d3dcompiler_47) or its options change, see HLSL.cpp.
constexpr const char* CacheVersion = "47-1";

// A compiled shader starts with this text, a hash, 1, then its total size.
constexpr size_t HeaderSize = 28;

bool IsComplete(const std::vector<uint8_t>& code)
{
    uint32_t size = 0;
    if(code.size() < HeaderSize || memcmp(code.data(), "DXBC", 4) != 0)
        return false;
    memcpy(&size, code.data() + HeaderSize - 4, sizeof(size));
    return size == code.size();
}
}

ShaderCache::ShaderCache(std::filesystem::path folder) : m_folder {std::move(folder)}
{
    std::error_code error;
    std::filesystem::create_directories(m_folder, error);
}

std::filesystem::path ShaderCache::File(const std::string& source, const char* profile) const
{
    const std::string key = std::format("{} {}\n{}", CacheVersion, profile, source);
    BYTE              hash[SHA256_BLOCK_SIZE];
    SHA256_CTX        context;
    sha256_init(&context);
    sha256_update(&context, reinterpret_cast<const BYTE*>(key.data()), key.size());
    sha256_final(&context, hash);

    std::string name;
    for(const BYTE value : hash)
        name += std::format("{:02x}", value);
    return m_folder / (name + ".dxbc");
}

std::vector<uint8_t> ShaderCache::Find(const std::string& source, const char* profile) const
{
    if(m_folder.empty())
        return {};
    std::ifstream file(File(source, profile), std::ios::binary);
    std::vector<uint8_t> code {std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
    return IsComplete(code) ? code : std::vector<uint8_t>();
}

void ShaderCache::Add(const std::string& source, const char* profile, const std::vector<uint8_t>& code) const
{
    if(m_folder.empty() || !IsComplete(code))
        return;

    // Renamed once complete: another process can read or write the same shader.
    const auto      path      = File(source, profile);
    auto            temporary = path;
    std::error_code error;
    temporary += std::format(".{}.tmp", _getpid());
    {
        std::ofstream file(temporary, std::ios::binary | std::ios::trunc);
        file.write(reinterpret_cast<const char*>(code.data()), code.size());
        file.close();
        if(file.good())
        {
            std::filesystem::rename(temporary, path, error);
            if(!error)
                return;
        }
    }
    std::filesystem::remove(temporary, error);
}
