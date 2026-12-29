#pragma once
#include <filesystem>
#include <ctime>
#include <cstdint>
#include <stdexcept>
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <sys/stat.h>
#include <fcntl.h>
#include <unistd.h>
#endif

namespace zfm::times {
namespace fs=std::filesystem;
inline std::uint64_t decimal(unsigned y,unsigned m,unsigned d,unsigned h,unsigned min,unsigned s){
    return y*10000000000ULL+m*100000000ULL+d*1000000ULL+h*10000+min*100+s;
}
inline bool valid(std::int64_t n){
    if(n<10000101000000LL || n>99991231235959LL)return false;
    const unsigned y=n/10000000000LL,m=n/100000000%100,d=n/1000000%100;
    constexpr unsigned days[]={0,31,28,31,30,31,30,31,31,30,31,30,31};
    return m && m<=12 && d && d<=days[m]+(m==2 && y%4==0 && (y%100!=0 || y%400==0))
        && n/10000%100<24 && n/100%100<60 && n%100<60;
}
#ifdef _WIN32
struct Stamp {FILETIME created{},modified{};};
inline void accessTime(const fs::path& path,Stamp& stamp,bool write,bool creation=false){
    auto h=CreateFileW(path.c_str(),write?FILE_WRITE_ATTRIBUTES:FILE_READ_ATTRIBUTES,
        FILE_SHARE_READ|FILE_SHARE_WRITE|FILE_SHARE_DELETE,nullptr,OPEN_EXISTING,
        FILE_FLAG_BACKUP_SEMANTICS|FILE_FLAG_OPEN_REPARSE_POINT,nullptr);
    if(h==INVALID_HANDLE_VALUE)throw fs::filesystem_error("Timestamp",path,std::error_code(GetLastError(),std::system_category()));
    const auto ok=write?SetFileTime(h,creation?&stamp.created:nullptr,nullptr,&stamp.modified)
                       :GetFileTime(h,&stamp.created,nullptr,&stamp.modified);
    const auto err=GetLastError();
    CloseHandle(h);
    if(!ok)throw fs::filesystem_error("Timestamp",path,std::error_code(err,std::system_category()));
}
inline Stamp read(const fs::path& path){Stamp stamp;accessTime(path,stamp,false);return stamp;}
inline void apply(const fs::path& path,Stamp stamp){accessTime(path,stamp,true,true);}
inline std::uint64_t encode(FILETIME ft){
    SYSTEMTIME t{};
    if(!FileTimeToSystemTime(&ft,&t) || t.wYear>9999)throw std::runtime_error("Invalid UTC timestamp");
    return decimal(t.wYear,t.wMonth,t.wDay,t.wHour,t.wMinute,t.wSecond);
}
inline std::uint64_t now(){FILETIME ft;GetSystemTimeAsFileTime(&ft);return encode(ft);}
inline std::uint64_t fileDate(const fs::path& path){return encode(read(path).modified);}
#else
using Stamp=timespec;
inline Stamp read(const fs::path& path){
    struct stat s{};
    if(::lstat(path.c_str(),&s))throw fs::filesystem_error("Timestamp",path,std::error_code(errno,std::generic_category()));
#ifdef __APPLE__
    return s.st_mtimespec;
#else
    return s.st_mtim;
#endif
}
inline void apply(const fs::path& path,Stamp stamp){
    const timespec times[2]={{0,UTIME_OMIT},stamp};
    if(::utimensat(AT_FDCWD,path.c_str(),times,AT_SYMLINK_NOFOLLOW))
        throw fs::filesystem_error("Timestamp",path,std::error_code(errno,std::generic_category()));
}
inline std::uint64_t encode(time_t seconds){
    std::tm t{};
    if(!gmtime_r(&seconds,&t) || t.tm_year < -900 || t.tm_year>8099)throw std::runtime_error("Invalid UTC timestamp");
    return decimal(t.tm_year+1900,t.tm_mon+1,t.tm_mday,t.tm_hour,t.tm_min,t.tm_sec);
}
inline std::uint64_t now(){return encode(std::time(nullptr));}
inline std::uint64_t fileDate(const fs::path& path){return encode(read(path).tv_sec);}
#endif
inline void restoreDate(const fs::path& path,std::int64_t n){
    if(!valid(n))return; // Absent or malformed optional metadata must not become today's date in the index.
#ifdef _WIN32
    SYSTEMTIME t{};
    t.wYear=n/10000000000LL;t.wMonth=n/100000000%100;t.wDay=n/1000000%100;
    t.wHour=n/10000%100;t.wMinute=n/100%100;t.wSecond=n%100;
    Stamp stamp;
    if(!SystemTimeToFileTime(&t,&stamp.modified))throw std::runtime_error("UTC timestamp out of range");
    accessTime(path,stamp,true);
#else
    std::tm t{};
    t.tm_year=n/10000000000LL-1900;t.tm_mon=n/100000000%100-1;t.tm_mday=n/1000000%100;
    t.tm_hour=n/10000%100;t.tm_min=n/100%100;t.tm_sec=n%100;
    const auto seconds=timegm(&t);
    if(encode(seconds)!=std::uint64_t(n))throw std::runtime_error("UTC timestamp out of range");
    apply(path,{seconds,0});
#endif
}
}
