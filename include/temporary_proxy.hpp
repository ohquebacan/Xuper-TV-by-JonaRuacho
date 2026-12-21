#pragma once
#include <chrono>
#include <mutex>
#include <string>

namespace xs {
// Controls routing of new service requests only; it does not control a VPN.
class TemporaryProxy {
    std::mutex mutex_;
    std::string address_;
    std::chrono::steady_clock::time_point until_{};
    int seconds_=90;
public:
    bool configure(const std::string& address, int seconds) {
        std::lock_guard<std::mutex> lock(mutex_);
        if ((address.rfind("http://",0)!=0 && address.rfind("socks5h://",0)!=0) ||
            address.find_first_of("@/?# \t\r\n",address.find("://")+3)!=std::string::npos ||
            address.size()>255 || address.find(':',address.find("://")+3)==std::string::npos ||
            seconds<1 || seconds>600) return false;
        address_=address; seconds_=seconds; return true;
    }
    bool start() {
        std::lock_guard<std::mutex> lock(mutex_);
        if(address_.empty()) return false;
        until_=std::chrono::steady_clock::now()+std::chrono::seconds(seconds_); return true;
    }
    void stop() { std::lock_guard<std::mutex> lock(mutex_); until_={}; }
    std::string active_address() {
        std::lock_guard<std::mutex> lock(mutex_);
        return std::chrono::steady_clock::now()<until_?address_:std::string{};
    }
};
inline TemporaryProxy temporary_proxy;
}
