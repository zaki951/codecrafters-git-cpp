#pragma once

#include <curl/curl.h>
#include "common.h"
#include "packfile.h"






class GitHttp {
public:
    GitHttp(const GitHttp&) = delete;
    GitHttp& operator=(const GitHttp&) = delete;
    GitHttp(GitHttp&& other) noexcept
        : _curl(other._curl),
          _url(std::move(other._url))
    {
        other._curl = nullptr;
    }

    static std::optional<GitHttp> build(const std::string& url) {
        CURL *curl = curl_easy_init();
        if (!curl) return std::nullopt;
        
        return GitHttp{curl, url};
    }

    static unsigned long write_data(void* contents, size_t size, size_t nmemb, void* userp) {
        if (!userp || !contents) 
            return 0;
        auto* str = static_cast<std::string*>(userp);
        str->append(static_cast<char*>(contents), size * nmemb);
        return size * nmemb;
    }
    
    int clone() {
        if (!_curl) return EXIT_FAILURE;
        char *ct;
        /* ask for the content-type */
        std::string readBuffer;
        curl_easy_setopt(_curl, CURLOPT_URL, add_inforef_suffix(_url).c_str());
        // curl_easy_setopt(_curl, CURLOPT_VERBOSE, 1L);
        curl_easy_setopt(_curl, CURLOPT_WRITEFUNCTION, write_data);
        curl_easy_setopt(_curl, CURLOPT_WRITEDATA, &readBuffer);

        if (curl_easy_perform(_curl) != CURLE_OK) {
            return EXIT_FAILURE;
        }

        std::cout << readBuffer << std::endl;
        if (auto val = build_packetfile(readBuffer); val.has_value()) {
            if (auto header = val->get_header(); header.has_value()) {
                send_post(*header);
            }
        }
        return EXIT_SUCCESS;
    }


    int send_post(const Ref& ref) {
    
    std::string post_data =
        std::format("0012command=fetch\n"
        "001bagent=git/2.51.0-Linux\n"
        "0017object-format=sha1\n"
        "0001"
        "000ethin-pack\n"
        "0010no-progress\n"
        "000eofs-delta\n"
        "0032want {}\n"
        "0009done\n"
        "0000", ref.sha);

        struct curl_slist* headers = nullptr;
        headers = curl_slist_append(headers, "Content-Type: application/x-git-upload-pack-request");
        headers = curl_slist_append(headers, "accept: application/x-git-upload-pack-result");
        headers = curl_slist_append(headers, "git-protocol: version=2");

        curl_easy_setopt(_curl, CURLOPT_POST, 1L);
        curl_easy_setopt(_curl, CURLOPT_POSTFIELDS, post_data.c_str());
        curl_easy_setopt(_curl, CURLOPT_POSTFIELDSIZE, post_data.size());
        curl_easy_setopt(_curl, CURLOPT_VERBOSE, 1L);
        curl_easy_setopt(_curl, CURLOPT_URL, add_upload_pack_suffix(_url).c_str());
        curl_easy_setopt(_curl, CURLOPT_HTTPHEADER, headers);
        curl_easy_setopt(_curl, CURLOPT_WRITEFUNCTION, write_data);

        
        std::cout << post_data << std::endl;
        std::string response;
        curl_easy_setopt(_curl, CURLOPT_WRITEDATA, &response);
        
        
        if (curl_easy_perform(_curl) != CURLE_OK) {
            curl_slist_free_all(headers);
            return EXIT_FAILURE;
        } 
        std::cout << "post response:"<< std::endl;
    
        std::cout << std::endl;
        curl_slist_free_all(headers);
        return EXIT_SUCCESS;
    }

    ~GitHttp() {
        if (_curl) {
            curl_easy_cleanup(_curl);    
        }
    }

    std::string add_upload_pack_suffix(const std::string& s) {
        const char* SUFFIX = "/git-upload-pack";
        return s + SUFFIX;
    }

    std::string add_inforef_suffix(const std::string& s) {
        const char* SUFFIX = "/info/refs?service=git-upload-pack";
        return s + SUFFIX;
    }
private:
    GitHttp(CURL* curl, const std::string& url) : _curl(curl), _url(url) {}
    std::string _url;
    CURL* _curl;
};