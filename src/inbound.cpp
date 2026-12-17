#include "inbound.hpp"
#include <algorithm>
#include <array>
#include <ctime>
#include <fstream>
#include <iostream>
#include <map>
#include <set>
#include <sstream>
#include <tuple>
#include <sys/stat.h>

namespace net {
namespace fs=std::filesystem;

static std::string upper(std::string s)
{
    for(char &c:s) if(c>='a' && c<='z') c-=32;
    return s;
}
static std::string field(const unsigned char *p,size_t n)
{
    return std::string(p,std::find(p,p+n,0));
}
static unsigned word(const unsigned char *p) { return p[0]+256u*p[1]; }

// Use the local file status time. A transfer can preserve the sender's mtime.
static Integer arrival(const fs::path &path)
{
#ifdef _WIN32
    struct _stat64 st;
    require(_wstat64(path.c_str(),&st)==0,"cannot stat "+path.string());
#else
    struct stat st;
    require(stat(path.c_str(),&st)==0,"cannot stat "+path.string());
#endif
    return st.st_ctime;
}

static std::string address_text(const Address &a)
{
    auto s=std::to_string(a.zone)+":"+std::to_string(a.net)+"/"+std::to_string(a.node);
    if(a.point) s+="."+std::to_string(a.point);
    return s;
}

static void addresses(const Bytes &msg,Address &from,Address &to)
{
    const auto *p=msg.data();
    from={uint16_t(word(p+178)),uint16_t(word(p+172)),uint16_t(word(p+168)),uint16_t(word(p+182))};
    to={uint16_t(word(p+176)),uint16_t(word(p+174)),uint16_t(word(p+166)),uint16_t(word(p+180))};
    auto body=field(p+190,msg.size()-190);
    for(size_t pos=0;pos<body.size();) {
        size_t end=body.find_first_of("\r\n",pos);
        auto line=body.substr(pos,end==body.npos ? end : end-pos);
        if(line.compare(0,6,"\001INTL ")==0) {
            std::istringstream args(line.substr(6));
            std::string a,b;
            Address dest,source;
            require((args>>a>>b) && ftn_address(a.c_str(),&dest) && ftn_address(b.c_str(),&source),"invalid INTL");
            dest.point=to.point; source.point=from.point;
            to=dest; from=source;
        } else if(line.compare(0,6,"\001FMPT ")==0 || line.compare(0,6,"\001TOPT ")==0) {
            std::istringstream args(line.substr(6));
            unsigned point;
            require((args>>point) && point<=65535,"invalid FTN point");
            (line[1]=='F' ? from : to).point=uint16_t(point);
        }
        if(end==body.npos) break;
        pos=end+1;
    }
}

std::vector<InboundMail> inbound_mail(const MailSettings &settings,
    const std::string &league,const std::string &local,const std::string &hub,bool &errors)
{
    Address local_address;
    require(ftn_address(local.c_str(),&local_address),"invalid local FTN address");
    std::map<std::string,fs::path> files;
    for(const auto &e:fs::directory_iterator(settings.inbound)) {
        auto name=upper(e.path().filename().string());
        if(!ftn_packet_name(name.c_str()) || name.substr(9)!=league || !fs::is_regular_file(e.symlink_status())) continue;
        if(!files.emplace(name,e.path()).second) files[name].clear();
    }
    std::vector<InboundMail> mail;
    std::set<std::string> enveloped;
    auto messages=settings.netmail.empty() ? fs::directory_iterator{} : fs::directory_iterator(settings.netmail);
    for(const auto &e:messages) {
        if(upper(e.path().extension().string())!=".MSG" || !fs::is_regular_file(e.symlink_status())) continue;
        try {
            std::array<unsigned char,190> h;
            std::ifstream file(e.path(),std::ios::binary);
            if(!file.read(reinterpret_cast<char*>(h.data()),h.size())) continue;
            unsigned attr=word(h.data()+186);
            if(!(attr&0x10) || (attr&0x0108)) continue;
            auto subject=field(h.data()+72,72);
            if(!subject.empty() && subject.front()=='^') subject.erase(0,1);
            auto name=upper(subject.substr(subject.find_last_of("/\\:")+1));
            if(!ftn_packet_name(name.c_str()) || name.substr(9)!=league) continue;
            // A bad or misaddressed envelope must never fall back to direct import.
            enveloped.insert(name);
            if(upper(field(h.data()+36,36))!="SCRAP LEAGUE") continue;
            auto msg=read_file(e.path().string());
            require(msg.size()>=191 && msg.back()==0 && std::equal(h.begin(),h.end(),msg.begin()),"incomplete netmail");
            Address from,to;
            addresses(msg,from,to);
            // Same-zone netmail can omit INTL and leave the zone words zero.
            if(!to.zone) to.zone=local_address.zone;
            if(!from.zone) from.zone=to.zone;
            auto sender=address_text(from);
            if(address_text(to)!=local || (local!=hub && sender!=hub)) continue;
            auto found=files.find(name);
            fs::path packet;
            Integer stamp=arrival(e.path());
            if(found!=files.end()) {
                packet=found->second;
                require(!packet.empty(),"multiple inbound files named "+name);
                stamp=std::max(stamp,arrival(packet));
            }
            mail.push_back({e.path(),packet,sender,name,std::stoi(name.substr(2,2),nullptr,36),
                            std::min(stamp,Integer(std::time(nullptr))),std::move(msg)});
        } catch(const std::exception &err) {
            if(fs::exists(e.path())) { std::cerr<<e.path()<<": "<<err.what()<<"\n"; errors=true; }
        }
    }
    if(settings.direct) {
        for(const auto &[name,path]:files) {
            if(enveloped.count(name)) continue;
            try {
                require(!path.empty(),"multiple inbound files named "+name);
                mail.push_back({{},path,{},name,std::stoi(name.substr(2,2),nullptr,36),
                                std::min(arrival(path),Integer(std::time(nullptr))),{}});
            } catch(const std::exception &err) {
                std::cerr<<name<<": "<<err.what()<<"\n";
                errors=true;
            }
        }
    }
    std::sort(mail.begin(),mail.end(),[](const InboundMail &a,const InboundMail &b){
        return std::tie(a.arrived,a.name,a.message)<std::tie(b.arrived,b.name,b.message);
    });
    return mail;
}

void retire_mail(const InboundMail &mail)
{
    // Another delivery can replace a numbered message or packet between transactions.
    const auto &path=mail.input_path();
    if(!fs::exists(path) || read_file(path.string())!=mail.original) return;
    if(!mail.message.empty() && !mail.attachment.empty()) fs::remove(mail.attachment);
    fs::remove(path);
}
}
