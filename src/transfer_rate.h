#pragma once
#include <array>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <string>

namespace zfm::console {
class TransferRate {
    using Clock=std::chrono::steady_clock;
    struct Sample { Clock::time_point time; std::uint64_t bytes; };
    // Eight 125 ms intervals. Elapsed time is measured even on slow terminals.
    std::array<Sample,8> history{};
    unsigned next=1;
public:
    explicit TransferRate(Clock::time_point start=Clock::now()){history.fill({start,0});}
    double sample(std::uint64_t bytes,Clock::time_point now=Clock::now()){
        const auto old=history[next];
        history[next]={now,bytes};
        next=(next+1)%history.size();
        const double seconds=std::chrono::duration<double>(now-old.time).count();
        return seconds>0 && bytes>=old.bytes?(bytes-old.bytes)/seconds:0;
    }
};
inline std::string speedText(double rate,bool ru){
    static constexpr const char* units[]={"B/s","KiB/s","MiB/s","GiB/s","TiB/s","PiB/s","EiB/s"};
    static constexpr const char* russian[]={"Б/с","КБ/с","МБ/с","ГБ/с","ТБ/с","ПБ/с","ЭБ/с"};
    int unit=0;
    while(rate>=1024 && unit<6){rate/=1024;++unit;}
    char number[32];
    std::snprintf(number,sizeof number,unit && rate<100?"%.1f":"%.0f",rate);
    std::string text=number;
    if(ru)for(auto& c:text)if(c=='.')c=',';
    return text+" "+(ru?russian:units)[unit];
}
}
