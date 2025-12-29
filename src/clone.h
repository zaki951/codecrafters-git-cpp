#pragma once

#include <curl/curl.h>
#include "common.h"
#include "packfile.h"
#include <cassert>
#include <experimental/scope>
#include "refdelta.h"


struct PackHeader {
    int version;
    int count;
};


enum class ObjectType {
    RangeMin = 0,
    Commit,
    Tree,
    Blob,
    Tag,
    OfsDelta = 6,
    RefDelta = 7,
    RangeMax,
};

struct ObjectHeader {
    ObjectType type;
    int size;
};


std::string::const_iterator parse_pack_header(const std::string& s, PackHeader& p) {
    size_t start = std::string::npos;

    for (size_t i = 0; i + 4 <= s.size(); ++i) {
        if (s.substr(i, 4) == "PACK") {
            start = i;
            break;
        }
    }

    if (start == std::string::npos) {
        return s.end();
    }

    if (s.size() - start < 12) {
        throw std::runtime_error("Incomplete header");
    }

    p.version =
        (uint8_t)s[start + 4] << 24 |
        (uint8_t)s[start + 5] << 16 |
        (uint8_t)s[start + 6] << 8  |
        (uint8_t)s[start + 7];

    p.count =
        (uint8_t)s[start + 8] << 24 |
        (uint8_t)s[start + 9] << 16 |
        (uint8_t)s[start + 10] << 8 |
        (uint8_t)s[start + 11];


    return s.begin() + start + 12;
}



size_t parse_varint(std::string_view s, size_t& i) {
    assert(i < s.size());
    char c = s[i++];
    size_t size = c & 0x0F;

    int shift = 4;
    while (c & 0x80) {
        if (i >= s.size()) {
            throw std::runtime_error("Incomplete object header");
        }
        c = (uint8_t)s[i++];
        size |= (uint64_t)(c & 0x7F) << shift;
        shift += 7;
    }
    return size;
}



std::string::const_iterator
parse_object_header(const std::string& s, size_t start, ObjectHeader& o)
{
    size_t i = start;
    uint8_t c = (uint8_t)s[i];

    o.type = static_cast<ObjectType>((c >> 4) & 0x07);
    o.size = parse_varint(s, i);
    return s.begin() + i; // début des données compressées
}


class GitHttp {
public:
    GitHttp(const GitHttp&) = delete;
    GitHttp& operator=(const GitHttp&) = delete;
    GitHttp(GitHttp&& other) noexcept
        : _curl(other._curl),
          _url(std::move(other._url)),
          _out(std::move(other._out))
    {
        other._curl = nullptr;
    }

    static std::optional<GitHttp> build(const std::string& url, const std::string& out) {
        CURL *curl = curl_easy_init();
        if (!curl) return std::nullopt;
        if (!std::filesystem::create_directory(out)) {
            return std::nullopt;
        }
        if (!init_dir(out + "/")) {
            std::cerr << out << " already exists" << std::endl;
            return std::nullopt;
        }

        return GitHttp{curl, url, out};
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

    std::pair<std::vector<uint8_t>, size_t>
    decompress_object_with_offset(
        const std::string& pack,
        size_t start)
    {
        z_stream strm {};

        (uint8_t)pack[start + 1];

        if (inflateInit(&strm) != Z_OK) {
            throw std::runtime_error("inflateInit failed");
        }

        strm.next_in  = reinterpret_cast<Bytef*>(const_cast<char*>(pack.data() + start));
        strm.avail_in = pack.size() - start;

        std::vector<uint8_t> output;
        output.resize(4096);

        strm.next_out  = output.data();
        strm.avail_out = output.size();

        while (true) {
            int ret = inflate(&strm, Z_NO_FLUSH);

            if (ret == Z_STREAM_END) {
                break;
            }

            if (ret != Z_OK) {
                inflateEnd(&strm);
                std::cout << "RET : " << ret << std::endl;
                throw std::runtime_error("inflate error");
            }

            if (strm.avail_out == 0) {
                size_t old_size = output.size();
                output.resize(old_size * 2);

                strm.next_out  = output.data() + old_size;
                strm.avail_out = old_size;
            }
        }

        inflateEnd(&strm);

        output.resize(strm.total_out);

        size_t compressed_used =
            (pack.size() - start) - strm.avail_in;

        return {output, start + compressed_used};
    }


    std::string extract_pack_from_sideband(const std::string& response)
    {
        std::string pack;
        size_t i = 0;

        while (i + 4 <= response.size()) {
            // pkt-line length (ASCII hex)
            uint16_t len = std::stoi(response.substr(i, 4), nullptr, 16);
            i += 4;

            if (len == 0) break; // "0000" flush

            len -= 4; // payload size
            if (i + len > response.size()) break;

            char channel = response[i++];
            len--;

            if (channel == '\x01') {
                // channel 1 = PACK DATA
                pack.append(response.data() + i, len);
            }

            // skip payload
            i += len;
        }

        return pack;
    }


    std::array<std::byte, 20> parse_binary_hash(std::string::const_iterator& it, const std::string::const_iterator& end) {
        if (it + 20 > end) {
            throw std::runtime_error("Not enough data");
        }
        std::array<std::byte, 20> sha;
        for (int i =  0; i < 20; ++i) {
            sha[i] = (std::byte)*it++;
        }
        return sha; 
    }

    int on_blob_recv(const std::string& response, std::string::const_iterator& it) {
        auto [v, offset] = decompress_object_with_offset(response, it - response.begin());
        BlobWriter bw {};

        if (auto hash = bw.write_file_into(_out, {v.begin(), v.end()}); !hash.has_value()) {
            std::cerr << "Can't write into" << std::endl;
            return EXIT_FAILURE;
        }
        it = response.begin() + offset;
        return EXIT_SUCCESS;
    }


    int on_commit_recv(const std::string& response, std::string::const_iterator& it) {
        auto [v, offset] = decompress_object_with_offset(response, it - response.begin());
        CommitWriter cw {};

        if (auto hash = cw.write_file_into(_out, {v.begin(), v.end()}); !hash.has_value()) {
            std::cerr << "Can't write into" << std::endl;
            return EXIT_FAILURE;
        }
        it = response.begin() + offset;
        return EXIT_SUCCESS;
    }

    size_t on_refdelta_recv(const std::string& response, std::string::const_iterator& it) {
        auto b_hash = parse_binary_hash(it, response.end()); 
        auto [v, offset] = decompress_object_with_offset(response, it - response.begin());
        std::string_view view(reinterpret_cast<const char*>(v.data()), v.size());
        size_t i = 0;
        size_t src_size = parse_varint(view, i);
        size_t target_size = parse_varint(view, i);

        RefDelta rf {_out, _out + "/" + FileReader::get_file_from_binary_hash(b_hash), view.substr(i), src_size, target_size};
        return offset;
    }

    int on_tree_recv(const std::string& response, std::string::const_iterator& it) {
        auto [v, offset] = decompress_object_with_offset(response, it - response.begin());

        if (auto hash = TreeWriter::create_tree_file_from_content(_out, {v.begin(), v.end()}); !hash.has_value()) {
            std::cerr << "Can't write into" << std::endl;
            return EXIT_FAILURE;
        } 
        it = response.begin() + offset;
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
        std::println("ref sha: " , ref.sha);
        std::string response;
        curl_easy_setopt(_curl, CURLOPT_WRITEDATA, &response);
        
        if (curl_easy_perform(_curl) != CURLE_OK) {
            curl_slist_free_all(headers);
            return EXIT_FAILURE;
        } 
        std::cout << "post response:"<< std::endl;
        PackHeader pHeader;
        response = extract_pack_from_sideband(response);
        std::string::const_iterator it = parse_pack_header(response, pHeader);

        std::experimental::scope_exit([&](){
            curl_slist_free_all(headers);
        });

        while (it < response.end() - 20) {
            ObjectHeader oh;
            it = parse_object_header(response, it - response.begin(), oh);

            size_t current_offset = it - response.begin();
            size_t next_offset = 0;

            if (oh.type == ObjectType::RefDelta) {
                next_offset = on_refdelta_recv(response, it);
            } 
            else if (oh.type == ObjectType::OfsDelta) {
                std::abort();
            }
            else {
                // Objets standards (Commit, Tree, Blob)
                auto [v, offset] = decompress_object_with_offset(response, it - response.begin());
                next_offset = offset;

                if (oh.size > 0) {
                    if (oh.type == ObjectType::Commit) on_commit_recv(response, it);
                    else if (oh.type == ObjectType::Blob) on_blob_recv(response, it);
                    else if (oh.type == ObjectType::Tree) on_tree_recv(response, it);
                }
            }

            // 3. on saute à l'objet suivant dans tous les cas
            it = response.begin() + next_offset;
        }
        parse_binary_hash(it, response.end());
        assert(it == response.end());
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
    GitHttp(CURL* curl, const std::string& url, const std::string& out) 
        : _curl(curl), _url(url), _out(out) {
        }
    std::string _url;
    std::string _out;
    CURL* _curl;
};