#include "strings.h"
#include "default_text.h"
#include <filesystem>
#include <fstream>
#include <sstream>

namespace MoreCombatInfo {
const std::string TextCatalog::missing_ = "--";

namespace {
std::string trim(std::string value) {
    const auto first=value.find_first_not_of(" \t\r\n");
    if(first==std::string::npos)return {};
    const auto last=value.find_last_not_of(" \t\r\n");
    return value.substr(first,last-first+1);
}
}

namespace {
bool parse(std::istream& input,std::unordered_map<std::string,std::string>& values,std::string& error) {
        std::string section,line;
        std::size_t lineNumber=0;
        while(std::getline(input,line)){
            ++lineNumber;
            if(lineNumber==1&&line.size()>=3&&
               static_cast<unsigned char>(line[0])==0xEF&&
               static_cast<unsigned char>(line[1])==0xBB&&
               static_cast<unsigned char>(line[2])==0xBF)line.erase(0,3);
            line=trim(line);
            if(line.empty()||line[0]==';'||line[0]=='#')continue;
            if(line.front()=='['&&line.back()==']'){
                section=trim(line.substr(1,line.size()-2));
                if(section.empty()){error="Language resource contains an empty section.";return false;}
                continue;
            }
            const auto equals=line.find('=');
            if(equals==std::string::npos||section.empty()){
                std::ostringstream message;
                message<<"Language resource syntax error at line "<<lineNumber<<'.';
                error=message.str();return false;
            }
            const auto key=trim(line.substr(0,equals));
            if(key.empty()){error="Language resource contains an empty key.";return false;}
            values[section+'.'+key]=trim(line.substr(equals+1));
        }
        if(input.bad()){error="Language resource could not be read.";return false;}
        return true;
}
}

TextCatalog::TextCatalog() {
    std::istringstream input(defaultEnglish);std::string error;
    parse(input,values_,error);
}

bool TextCatalog::load(const std::wstring& path,std::string& error) noexcept {
    error.clear();
    try {
        std::istringstream fallback(defaultEnglish);
        std::unordered_map<std::string,std::string> defaults;
        if(!parse(fallback,defaults,error))return false;
        values_=defaults;
        std::ifstream input(std::filesystem::path(path),std::ios::binary);
        if(!input){error="External English resource unavailable; using built-in English.";return false;}
        if(!parse(input,defaults,error))return false;
        values_=std::move(defaults);
        return true;
    }catch(...){
        error="Language resource could not be read.";
        return false;
    }
}

const std::string& TextCatalog::get(const std::string& key) const noexcept {
    const auto found=values_.find(key);
    return found==values_.end()?missing_:found->second;
}

bool TextCatalog::contains(const std::string& key) const noexcept {
    return values_.find(key)!=values_.end();
}
}
