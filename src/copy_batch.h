#pragma once
#include "console_gui.h"
#include "staging.h"
#include "file_times.h"
#include <fstream>
#include <vector>
#include <memory>
#include <algorithm>
#ifdef _WIN32
#include <windows.h>
#endif

namespace zfm {
namespace fs=std::filesystem;
class CopyBatch {
    struct Entry {fs::path src,dst; fs::file_type type; std::uint64_t size;};
    std::vector<Entry> entries;
    std::uint64_t total=0;
    void append(const fs::path& src,const fs::path& dst){
        const auto kind=fs::symlink_status(src).type();
        if(kind!=fs::file_type::regular && kind!=fs::file_type::directory && kind!=fs::file_type::symlink)
            throw fs::filesystem_error("Copy",src,std::make_error_code(std::errc::operation_not_supported));
        const auto size=kind==fs::file_type::regular?fs::file_size(src):0;
        entries.push_back({src,dst,kind,size});
        total+=size;
    }
#ifdef _WIN32
    struct Context {
        const console::ProgressCallback& stop;
        std::uint64_t base,size,total;
        bool aborted=false;
    };
    static DWORD CALLBACK notify(LARGE_INTEGER,LARGE_INTEGER bytes,LARGE_INTEGER,LARGE_INTEGER,
                                 DWORD,DWORD,HANDLE,HANDLE,LPVOID opaque){
        auto& ctx=*static_cast<Context*>(opaque);
        const auto n=std::min<std::uint64_t>(ctx.size,bytes.QuadPart);
        ctx.aborted=ctx.stop(ctx.base+n,ctx.total);
        return ctx.aborted?PROGRESS_CANCEL:PROGRESS_CONTINUE;
    }
#endif
public:
    void add(const fs::path& src,const fs::path& dst,const console::ProgressCallback& stop){
        append(src,dst);
        if(entries.back().type!=fs::file_type::directory)return;
        for(auto& child:fs::recursive_directory_iterator(src)){
            if(stop(0,0))return;
            append(child.path(),dst/child.path().lexically_relative(src));
        }
    }
    bool run(const console::ProgressCallback& stop)const{
        std::uint64_t done=0;
        std::vector<std::pair<fs::path,times::Stamp>> directories;
#ifndef _WIN32
        constexpr size_t chunk=1024*1024;
        auto buffer=std::make_unique<char[]>(chunk);
#endif
        for(const auto& item:entries){
            if(stop(done,total))return false;
            const auto& src=item.src;
            const auto& dst=item.dst;
            const bool link=fs::is_symlink(fs::symlink_status(dst));
            if(link && item.type==fs::file_type::symlink && fs::read_symlink(src).native()==fs::read_symlink(dst).native())
                continue; // Already copied before cancellation. Never follow a destination link.
            if(link || (fs::exists(dst) && fs::equivalent(src,dst)))
                throw fs::filesystem_error("Copy",dst,std::make_error_code(std::errc::file_exists));
            if(item.type==fs::file_type::directory){
                fs::create_directory(dst);
                directories.emplace_back(dst,times::read(src));
                continue;
            }
            if(item.type==fs::file_type::symlink){fs::copy_symlink(src,dst);continue;}
            if(fs::exists(dst) && !fs::is_regular_file(dst))
                throw fs::filesystem_error("Copy",dst,std::make_error_code(std::errc::file_exists));
            const auto stamp=times::read(src);
            StagingDirectory stage(dst);
            auto temp=stage.path()/"data";
#ifdef _WIN32
            Context ctx{stop,done,item.size,total};
            if(!CopyFileExW(src.c_str(),temp.c_str(),notify,&ctx,nullptr,COPY_FILE_FAIL_IF_EXISTS)){
                const auto error=GetLastError();
                if(ctx.aborted)return false;
                throw fs::filesystem_error("Copy",src,dst,std::error_code(error,std::system_category()));
            }
#else
            std::ifstream in(src,std::ios::binary);
            std::ofstream out(temp,std::ios::binary);
            if(!in || !out)throw fs::filesystem_error("Copy",src,dst,std::error_code(errno,std::generic_category()));
            std::uint64_t written=0;
            while(written<item.size){
                auto n=std::min<std::uint64_t>(chunk,item.size-written);
                if(!in.read(buffer.get(),n) || !out.write(buffer.get(),n))
                    throw fs::filesystem_error("Copy",src,dst,std::make_error_code(std::errc::io_error));
                written+=n;
                if(stop(done+written,total))return false;
            }
            out.close();
            if(!out)throw fs::filesystem_error("Copy",dst,std::make_error_code(std::errc::io_error));
            fs::permissions(temp,fs::status(src).permissions() & fs::perms::all);
#endif
            times::apply(temp,stamp);
            if(fs::file_size(temp)!=item.size || fs::file_size(src)!=item.size)
                throw fs::filesystem_error("Copy",src,dst,std::make_error_code(std::errc::io_error));
            if(stop(done+item.size,total))return false;
            fs::rename(temp,dst);
            done+=item.size;
        }
        for(auto it=directories.rbegin();it!=directories.rend();++it)times::apply(it->first,it->second);
        return true;
    }
};
}
