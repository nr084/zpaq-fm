#pragma once

#include <filesystem>
#include <functional>
#include <cstdint>
#include <string>
#include <vector>

namespace zfm::archive {

struct Options {
    unsigned threads=1, block=255, digits=0;
    bool force=false, keep=true, discard=true, directoryDates=true, maskDrives=true;
    bool verifyWritten=false;
    bool storeAds=false, extractAds=false, fullPaths=false, drives=false;
    bool all=false, asDate=false, showLatest=false, deleted=false, hideEmpty=false;
    bool fullState=false, custom=false;
    std::string format="$Y-$M-$D-$h-$m-$s", latest="00000000", until="_Until";
    int untilVersion=0;
};
std::function<void()> workerContext(const std::filesystem::path&);
void configure(const Options&);
bool encrypted(const std::filesystem::path&);
void newArchivePassword(const std::string&);
bool useNewArchivePassword(const std::filesystem::path&);
bool newArchivePasswordSet();
void password(const std::filesystem::path&,const std::string&);
bool hasPassword(const std::filesystem::path&);
void forget(const std::filesystem::path&);
struct Source {std::filesystem::path path;std::string name;};
struct Stats {std::uint64_t bytes=0, stored=0, reused=0, blocks=0;};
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
bool pack(const std::filesystem::path&,const std::vector<Source>&,int,Stats&,const ExtractProgress& cancel={},int rollback=0);
bool removeEntries(const std::filesystem::path&,const std::vector<std::string>&);
std::vector<std::string> search(const std::filesystem::path&,const std::string&,const ExtractProgress& cancel={});
bool verify(const std::filesystem::path& archive,const ExtractProgress& cancel={});
bool extract(const std::filesystem::path& archive, const std::filesystem::path& destination,
             const ExtractProgress& cancel={});
bool extractSelected(const std::filesystem::path& archive, const std::filesystem::path& destination,
                     const std::vector<std::string>& names, const std::string& prefix = {}, const ExtractProgress& cancel = {},bool browsing=false);
bool extractVersion(const std::filesystem::path& archive, const std::filesystem::path& destination, int version);
bool history(const std::filesystem::path& archive, std::string& text);
std::string describe(const std::filesystem::path& archive);
bool add(const std::filesystem::path& archive, const std::filesystem::path& source, int compressionLevel);
bool add(const std::filesystem::path& archive, const std::filesystem::path& source,
         int compressionLevel, const std::string& archiveName);

} // namespace zfm::archive
