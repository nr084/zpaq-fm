#pragma once
#include <chrono>
#include <filesystem>
#include <stdexcept>

namespace zfm {
// Keep the replacement on the target volume. This object owns only a
// directory it created itself, including when a write or rename throws.
class StagingDirectory {
    std::filesystem::path root;
public:
    explicit StagingDirectory(const std::filesystem::path& target)
        :root(target.parent_path()/(".zfm-stage-"+std::to_string(
            std::chrono::steady_clock::now().time_since_epoch().count()))){
        if(!std::filesystem::create_directory(root))
            throw std::runtime_error("Cannot create staging directory");
#ifndef _WIN32
        std::error_code ec;
        std::filesystem::permissions(root,std::filesystem::perms::owner_all,ec);
        if(ec){
            std::filesystem::remove(root,ec);
            throw std::runtime_error("Cannot set staging permissions");
        }
#endif
    }
    StagingDirectory(const StagingDirectory&)=delete;
    StagingDirectory& operator=(const StagingDirectory&)=delete;
    ~StagingDirectory(){
        std::error_code ignored;
        std::filesystem::remove_all(root,ignored);
    }
    const std::filesystem::path& path()const{return root;}
};
}
