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
    RefDelta  = 7,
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
        (uint8_t)s[start + 8]  << 24 |
        (uint8_t)s[start + 9]  << 16 |
        (uint8_t)s[start + 10] << 8  |
        (uint8_t)s[start + 11];

    return s.begin() + start + 12;
}


size_t parse_varint(std::string_view s, size_t& i) {
    assert(i < s.size());
    uint8_t c  = (uint8_t)s[i++];
    size_t size = c & 0x7F;
    int shift  = 7;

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


std::string::const_iterator parse_object_header(const std::string& s, size_t start, ObjectHeader& o) {
    size_t i  = start;
    uint8_t c = (uint8_t)s[i];

    o.type = static_cast<ObjectType>((c >> 4) & 0x07);
    o.size = parse_varint(s, i);
    return s.begin() + i;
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
        CURL* curl = curl_easy_init();
        if (!curl) return std::nullopt;

        try {
            std::filesystem::create_directories(out);
        } catch (const std::filesystem::filesystem_error& e) {
            std::cerr << "Failed to create output directory '" << out << "': " << e.what() << std::endl;
            return std::nullopt;
        }

        if (!init_dir(out + "/")) {
            std::filesystem::path gitdir = std::filesystem::path(out) / ".git";
            if (!std::filesystem::exists(gitdir)) {
                std::cerr << out << " could not initialize .git directory" << std::endl;
                return std::nullopt;
            } else {
                std::cerr << "Warning: .git already exists in " << out << std::endl;
            }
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

    int build_dir() {
        int ret = EXIT_FAILURE;

        try {
            std::string git_dir = _out + "/.git";

            std::ifstream head_file(git_dir + "/HEAD", std::ios::binary);
            std::string head_content((std::istreambuf_iterator<char>(head_file)),
                                     std::istreambuf_iterator<char>());

            std::string ref_path = head_content;
            size_t ref_pos = ref_path.find("ref: ");
            if (ref_pos == std::string::npos) {
                std::cerr << "Invalid HEAD" << std::endl;
                return ret;
            }

            ref_path = ref_path.substr(ref_pos + 5);
            ref_path.erase(ref_path.find_last_not_of("\n\r") + 1);

            std::ifstream ref_file(git_dir + "/" + ref_path);
            std::string commit_sha((std::istreambuf_iterator<char>(ref_file)),
                                   std::istreambuf_iterator<char>());
            commit_sha.erase(commit_sha.find_last_not_of("\n\r") + 1);

            std::vector<char> commit_file = read_git_object(git_dir, commit_sha);
            auto commit_decompressed = *FileReader::decompress_git_object(commit_file);

            std::string tree_sha = extract_tree_sha(commit_decompressed);

            if (build_tree_recursive(git_dir, _out, tree_sha) == EXIT_SUCCESS) {
                ret = EXIT_SUCCESS;
            }

        } catch (const std::exception& e) {
            std::cerr << "Error building directory: " << e.what() << std::endl;
        }

        return ret;
    }

    int clone() {
        int ret = EXIT_FAILURE;
        if (!_curl) return ret;

        std::string readBuffer;
        curl_easy_setopt(_curl, CURLOPT_URL, add_inforef_suffix(_url).c_str());
        curl_easy_setopt(_curl, CURLOPT_WRITEFUNCTION, write_data);
        curl_easy_setopt(_curl, CURLOPT_WRITEDATA, &readBuffer);

        if (curl_easy_perform(_curl) != CURLE_OK) {
            return ret;
        }
        if (auto val = build_packetfile(readBuffer); val.has_value()) {
            if (auto header = val->get_header(); header.has_value()) {
                ret = send_post(*header);
                if (ret == EXIT_SUCCESS) {
                    ret = build_dir();
                }
            }
        }
        return ret;
    }

    std::pair<std::vector<uint8_t>, size_t> decompress_object_with_offset(const std::string& pack, size_t start) {
        z_stream strm{};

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

        size_t compressed_used = (pack.size() - start) - strm.avail_in;
        return {output, start + compressed_used};
    }

    std::string extract_pack_from_sideband(const std::string& response) {
        std::string pack;
        size_t i = 0;

        while (i + 4 <= response.size()) {
            size_t len = std::stoul(response.substr(i, 4), nullptr, 16);
            i += 4;

            if (len == 0) break;    // flush packet: end of sideband data
            if (len == 1) continue; // delimiter packet (proto v2): skip
            if (len == 2) break;    // response-end packet (proto v2): done

            len -= 4;
            if (i + len > response.size()) break;

            char channel = response[i++];
            len--;

            if (channel == '\x01') {
                pack.append(response.data() + i, len);
            }

            i += len;
        }

        return pack;
    }

    std::array<std::byte, 20> parse_binary_hash(std::string::const_iterator& it, const std::string::const_iterator& end) {
        if (it + 20 > end) {
            throw std::runtime_error("Not enough data");
        }
        std::array<std::byte, 20> sha;
        for (int i = 0; i < 20; ++i) {
            sha[i] = (std::byte)*it++;
        }
        return sha;
    }

    int on_blob_recv(const std::string& response, std::string::const_iterator& it) {
        auto [v, offset] = decompress_object_with_offset(response, it - response.begin());
        BlobWriter bw{};

        if (auto hash = bw.write_file_into(_out, {v.begin(), v.end()}); !hash.has_value()) {
            std::cerr << "Can't write into" << std::endl;
            return EXIT_FAILURE;
        }
        it = response.begin() + offset;
        return EXIT_SUCCESS;
    }

    int on_commit_recv(const std::string& response, std::string::const_iterator& it) {
        auto [v, offset] = decompress_object_with_offset(response, it - response.begin());
        CommitWriter cw{};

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
        size_t src_size    = parse_varint(view, i);
        size_t target_size = parse_varint(view, i);

        RefDelta rf{_out, _out + "/" + FileReader::get_file_from_binary_hash(b_hash), view.substr(i), src_size, target_size};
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
        curl_easy_setopt(_curl, CURLOPT_URL, add_upload_pack_suffix(_url).c_str());
        curl_easy_setopt(_curl, CURLOPT_HTTPHEADER, headers);
        curl_easy_setopt(_curl, CURLOPT_WRITEFUNCTION, write_data);

        std::string response;
        curl_easy_setopt(_curl, CURLOPT_WRITEDATA, &response);

        if (curl_easy_perform(_curl) != CURLE_OK) {
            curl_slist_free_all(headers);
            return EXIT_FAILURE;
        }

        PackHeader pHeader;
        response = extract_pack_from_sideband(response);
        std::string::const_iterator it = parse_pack_header(response, pHeader);

        std::experimental::scope_exit([&]() {
            curl_slist_free_all(headers);
        });

        std::string commit_sha = ref.sha;

        while (it < response.end() - 20) {
            ObjectHeader oh;
            it = parse_object_header(response, it - response.begin(), oh);

            size_t next_offset = 0;

            if (oh.type == ObjectType::RefDelta) {
                next_offset = on_refdelta_recv(response, it);
            } else if (oh.type == ObjectType::OfsDelta) {
                std::abort();
            } else {
                auto [v, offset] = decompress_object_with_offset(response, it - response.begin());
                next_offset = offset;

                if (oh.size > 0) {
                    if (oh.type == ObjectType::Commit)    on_commit_recv(response, it);
                    else if (oh.type == ObjectType::Blob) on_blob_recv(response, it);
                    else if (oh.type == ObjectType::Tree) on_tree_recv(response, it);
                }
            }

            it = response.begin() + next_offset;
        }

        parse_binary_hash(it, response.end());
        assert(it == response.end());

        write_head(commit_sha);

        return EXIT_SUCCESS;
    }

    void write_head(const std::string& sha) {
        std::string git_dir = _out + "/.git";

        std::ofstream head_file(git_dir + "/HEAD", std::ios::binary);
        head_file << "ref: refs/heads/main\n";
        head_file.close();

        std::filesystem::create_directories(git_dir + "/refs/heads");

        std::ofstream ref_file(git_dir + "/refs/heads/main", std::ios::binary);
        ref_file << sha << "\n";
        ref_file.close();
    }

    ~GitHttp() {
        if (_curl) {
            curl_easy_cleanup(_curl);
        }
    }

    std::string add_upload_pack_suffix(const std::string& s) {
        return s + "/git-upload-pack";
    }

    std::string add_inforef_suffix(const std::string& s) {
        return s + "/info/refs?service=git-upload-pack";
    }

private:
    GitHttp(CURL* curl, const std::string& url, const std::string& out)
        : _curl(curl), _url(url), _out(out) {}

    std::string _url;
    std::string _out;
    CURL* _curl;

    std::string extract_tree_sha(const std::string& commit_content) {
        size_t tree_pos = commit_content.find(TREE_PREFIX);
        if (tree_pos == std::string::npos) {
            throw std::runtime_error("No tree in commit");
        }
        tree_pos += TREE_PREFIX.size();
        return commit_content.substr(tree_pos, 40);
    }

    std::vector<char> read_git_object(const std::string& git_dir, const std::string& sha) {
        if (sha.size() < 2) {
            throw std::runtime_error("Invalid SHA");
        }

        std::string file = git_dir + "/objects/" + sha.substr(0, 2) + "/" + sha.substr(2);

        std::ifstream f(file, std::ios::binary);
        if (!f.is_open()) {
            throw std::runtime_error("Cannot open object: " + file);
        }

        return std::vector<char>((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
    }

    int build_tree_recursive(const std::string& git_dir, const std::string& current_path, const std::string& tree_sha) {
        std::vector<char> tree_file = read_git_object(git_dir, tree_sha);
        auto tree_decompressed = *FileReader::decompress_git_object(tree_file);

        size_t pos = tree_decompressed.find('\0') + 1;

        while (pos < tree_decompressed.size()) {
            size_t space_pos = tree_decompressed.find(' ', pos);
            std::string mode = tree_decompressed.substr(pos, space_pos - pos);
            pos = space_pos + 1;

            size_t nul_pos = tree_decompressed.find('\0', pos);
            std::string name = tree_decompressed.substr(pos, nul_pos - pos);
            pos = nul_pos + 1;

            if (pos + 20 > tree_decompressed.size()) break;

            std::string entry_sha;
            for (int i = 0; i < 20; ++i) {
                entry_sha += std::format("{:02x}", (unsigned char)tree_decompressed[pos + i]);
            }
            pos += 20;

            std::string entry_path = current_path + "/" + name;

            if (mode == "40000") {
                std::filesystem::create_directory(entry_path);
                build_tree_recursive(git_dir, entry_path, entry_sha);
            } else {
                std::vector<char> blob_file = read_git_object(git_dir, entry_sha);
                auto blob_decompressed = *FileReader::decompress_git_object(blob_file);

                size_t blob_data_start = blob_decompressed.find('\0') + 1;
                std::string file_content(blob_decompressed.begin() + blob_data_start, blob_decompressed.end());

                std::ofstream out_file(entry_path, std::ios::binary);
                out_file.write(file_content.data(), file_content.size());
            }
        }

        return EXIT_SUCCESS;
    }
};
