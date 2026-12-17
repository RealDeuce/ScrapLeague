#pragma once
#include "net_worker.hpp"
#include <filesystem>

namespace net {
struct InboundMail {
    std::filesystem::path message, attachment;
    std::string sender, name;
    int board;
    Integer arrived;
    Bytes message_bytes;
};
std::vector<InboundMail> inbound_mail(const std::string &netmail,const std::string &inbound,
    const std::string &league,const std::string &local,const std::string &hub,bool &errors);
void retire_mail(const InboundMail &mail);
}
