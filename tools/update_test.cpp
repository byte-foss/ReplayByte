// Standalone offline tests. Compile this file alone with Windows SDK and bcrypt.lib.
#include "frontend/app/updates.cpp"
#include <cassert>
#include <cstdio>
int main(){
    winrt::init_apartment();
    using namespace rb;
    assert(Newer("0.1.0-beta.1","0.1.0"));
    assert(!Newer("0.1.0-beta.1","0.1.0-beta.2"));
    assert(!Newer("0.1.0","0.2.0-beta.1"));
    assert(Newer("0.1.0","0.2.0-beta.1",true));
    assert(Newer("0.1.0-beta.2","0.1.0-beta.10",true));
    assert(!Newer("0.2.0-beta.3","0.1.0"));
    assert(!Newer("0.2.0","0.2.0-beta.5",true));
    for(auto bad:{"0.1","0.2.3-beta.0","0.1.0-beta.1x","0.1.1/path","01.2.3","1.2.3.4"})
        assert(!Version(bad));
    std::string list=R"([{"tag_name":"v0.1.0","draft":false,"prerelease":false},{"tag_name":"v0.2.0-beta.1","draft":false,"prerelease":true},{"tag_name":"v9.0.0","draft":true,"prerelease":false},{"tag_name":"v8.0.0","draft":false,"prerelease":true}])";
    bool corrupt=false;
    auto stub=[&](std::string url){
        if(url.starts_with("https://api.github.com/"))return list;
        auto tag=url.substr(std::string(repo).size());
        tag.resize(tag.find('/'));
        return std::string("{\"version\":\"")+tag+"\",\"setupUrl\":\""+(corrupt?"https://invalid/":repo)+tag+
            "/ReplayByteSetup.exe\",\"setupSha256\":\""+std::string(64,'a')+"\",\"setupSize\":100000,\"notes\":\"Fixes\"}";
    };
    assert(Check(false,stub).version=="0.1.0");
    assert(Check(true,stub).version=="0.2.0-beta.1");
    corrupt=true;
    bool rejected=false;
    try{Check(false,stub);}catch(...){rejected=true;}
    assert(rejected);
    list=R"([{"tag_name":"v0.3.0-beta.2","draft":false,"prerelease":true}])";
    assert(Check(false,stub).version.empty());
    Updates u;
    u.due=0;
    assert(!u.Tick(false) && !u.task.valid());
    u.automatic=false;
    assert(!u.Tick(true) && !u.task.valid());
    auto complete=[&](bool beta){
        u.checkingBeta=beta;
        std::promise<Result> result;
        u.task=result.get_future();
        Result sample;
        sample.release.version=beta?"0.2.0-beta.1":"0.1.0";
        result.set_value(sample);
        assert(u.Tick(false));
    };
    complete(true);assert(!u.notify && !u.Available());
    complete(false);assert(u.notify && u.stable.version=="0.1.0");
    puts("PASS stable, manual beta, metadata, malformed versions, capture deferral, notifications");
}
