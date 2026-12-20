#pragma once
#include <curl/curl.h>
#include <mutex>
namespace xs {
// TLS sessions and DNS answers shared by every HTTP handle in the app: a new connection to a host
// that was already reached resumes its TLS session instead of a full handshake (slow on the Switch).
// Connections themselves are kept per thread (one persistent handle each); libcurl does not support
// sharing one connection cache between threads that run at the same time.
inline std::mutex& http_lock(int which){static std::mutex locks[CURL_LOCK_DATA_LAST];return locks[which];}
inline CURLSH* http_share(){
    static CURLSH* share=[]{
        curl_global_init(CURL_GLOBAL_DEFAULT); // held for the whole run, so persistent handles stay valid
        CURLSH* s=curl_share_init();if(!s)return s;
        curl_share_setopt(s,CURLSHOPT_LOCKFUNC,+[](CURL*,curl_lock_data d,curl_lock_access,void*){http_lock(d).lock();});
        curl_share_setopt(s,CURLSHOPT_UNLOCKFUNC,+[](CURL*,curl_lock_data d,void*){http_lock(d).unlock();});
        curl_share_setopt(s,CURLSHOPT_SHARE,CURL_LOCK_DATA_DNS);
        curl_share_setopt(s,CURLSHOPT_SHARE,CURL_LOCK_DATA_SSL_SESSION);
        return s;}();
    return share;
}
}
