#pragma once
#include <future>
#include <thread>
#include <string>
#include <array>
#include <charconv>
#include <optional>
#include <string_view>
#include <memory>
namespace rb {
using Key=std::array<int,4>;
inline std::optional<Key> Version(std::string_view v) {
    Key k{0,0,0,65536};
    for(int i=0;i<4;i++){
        int n=0;
        if(v.empty() || v[0]<'0'||v[0]>'9') return {};
        auto [p,ec]=std::from_chars(v.data(),v.data()+v.size(),n);
        if(ec!=std::errc{} || n>65535 || (v.front()=='0' && p-v.data()>1) || (i==3&&!n)) return {};
        k[i]=n;
        v.remove_prefix(p-v.data());
        if(i>=2 && v.empty()) return k;
        const std::string_view sep=i==2?"-beta.":".";
        if(!v.starts_with(sep)) return {};
        v.remove_prefix(sep.size());
    }
    return {};
}
inline bool Newer(std::string_view current,std::string_view candidate,bool beta=false){
    auto a=Version(current),b=Version(candidate);
    return a && b && *b>*a && (((*b)[3]!=65536)==beta);
}
struct Release {
    std::string version,notes,url,hash;
    uint64_t bytes=0;
};
struct Package {
    std::wstring path;
    void* lock=nullptr;
    ~Package();
};
struct Result {
    Release release;
    std::shared_ptr<Package> package;
    std::string error;
};
struct Updates {
    bool automatic=true, notify=false, checkingBeta=false, manualCheck=false;
    Release stable;
    bool Available() const {return !stable.version.empty();}
    uint64_t due=0;
    std::string status="Not checked yet", announced;
    Release release;
    std::shared_ptr<Package> package;
    std::future<Result> task;
    Updates();
    void Start(bool download,bool beta=false,bool manual=true);
    bool Tick(bool idle);
    void SetAuto(bool enabled);
    bool Launch();
};
}
