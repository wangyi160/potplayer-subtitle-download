#include "../native/setup_player.hpp"
#include <iostream>
using namespace oc;
int wmain(int argc,wchar_t** argv){
    try{
        if(argc!=2)throw std::runtime_error("Usage: setup-player-smoke FIXTURE_ROOT");
        struct Case {const wchar_t* name;bool known,allowed;WORD major,minor;};
        const Case cases[]={{L"legacy",true,false,1,6},{L"minimum",true,true,1,7},
            {L"numeric",true,true,1,10},{L"future",true,true,2,0},{L"unknown",false,false,0,0},
            {L"fallback",true,true,1,7},{L"core-preferred",true,false,1,6}};
        Json report=Json::array();
        for(auto test:cases){
            auto folder=setup_player::validate(fs::path(argv[1])/test.name);
            auto version=setup_player::version(folder);bool allowed=true;
            try{setup_player::require_supported(folder);}catch(const std::runtime_error&){allowed=false;}
            if(version.known!=test.known || allowed!=test.allowed ||
               version.major!=test.major || version.minor!=test.minor)
                throw std::runtime_error("Version-resource check failed: "+utf8(test.name));
            report.push_back({{"case",utf8(test.name)},{"version",utf8(version.display())},{"allowed",allowed}});
        }
        Json detected=Json::array();
        for(auto p:setup_player::detect())detected.push_back({{"path",str(p)},{"version",utf8(setup_player::version(p).display())}});
        std::cout<<Json{{"passed",true},{"cases",report},{"detected",detected}}.dump(2)<<std::endl;return 0;
    }catch(const std::exception& e){std::cerr<<e.what()<<std::endl;return 1;}
}
