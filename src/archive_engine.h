#pragma once

#include <filesystem>
#include <functional>
#include <cstdint>
#include <string>
#include <vector>

namespace zfm::archive {

void setEngine(const std::string& engine);
const char* engineName();

struct Entry { std::string name; std::uintmax_t size{}; std::int64_t modified{}; };
// Immediate children only. Folder names end with a slash.
bool listDirectory(const std::filesystem::path& archive, const std::string& prefix, std::vector<Entry>& entries);
bool listEntries(const std::filesystem::path& archive, std::vector<Entry>& entries);

bool list(const std::filesystem::path& archive, std::vector<std::string>& names);
// Called on the extraction thread. Return true to cancel. A zero total
// means the index is still being read or no byte count is available.
using ExtractProgress=std::function<bool(std::uint64_t,std::uint64_t)>;
std::vector<std::string> selectNames(const std::filesystem::path& archive,const std::string& prefix,
                                     const std::vector<std::string>& roots);
bool verify(const std::filesystem::path& archive);
bool extract(const std::filesystem::path& archive, const std::filesystem::path& destination,
             const ExtractProgress& cancel={});
bool extractSelected(const std::filesystem::path& archive, const std::filesystem::path& destination,
                     const std::vector<std::string>& names, const std::string& prefix = {}, const ExtractProgress& cancel = {});
bool extractVersion(const std::filesystem::path& archive, const std::filesystem::path& destination, int version);
bool history(const std::filesystem::path& archive, std::string& text);
std::string describe(const std::filesystem::path& archive);
bool add(const std::filesystem::path& archive, const std::filesystem::path& source, int compressionLevel);
bool add(const std::filesystem::path& archive, const std::filesystem::path& source,
         int compressionLevel, const std::string& archiveName);

} // namespace zfm::archive
