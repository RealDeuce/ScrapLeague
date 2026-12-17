#pragma once
#include "net_worker.hpp"
#include <filesystem>

namespace net {
struct InboundMail {
    std::filesystem::path message, attachment;
    std::string sender, name;
    int board;
    Integer arrived;
    Bytes original;
    const std::filesystem::path &input_path() const { return message.empty() ? attachment : message; }
};
std::vector<InboundMail> inbound_mail(const MailSettings &settings,
    const std::string &league,const std::string &local,const std::string &hub,bool &errors);
void retire_mail(const InboundMail &mail);
}
