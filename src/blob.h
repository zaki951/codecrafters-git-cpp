#pragma once

#include <exception>
#include <cstdint>
#include <cstddef>
#include <zlib.h>
#include <iostream>
#include <array>
#include <expected>

class BlobFileErr : public std::runtime_error {
public:
    explicit BlobFileErr(std::string_view msg) : std::runtime_error(std::string(msg)) {}

    static constexpr std::string_view FILE_NOT_FOUND = "file not found"; 

};

enum class BlobError {
    InflateInitFailed,
    ParseError
};



class Blob {
public :
    static constexpr size_t CHUNK_SIZE = 4096;
    Blob(std::string_view hash) : file (get_file_from_hash(hash).c_str(), std::ios::binary) {    
        if (!file) {
            throw BlobFileErr(BlobFileErr::FILE_NOT_FOUND);
        }
    }

    std::string get_file_from_hash(std::string_view hash) const {
        if (hash.size() < 3) {
            return "";
        } else {
            return ".git/objects/" +
                std::string(hash.substr(0, 2)) +
                "/" +
                std::string(hash.substr(2));
        }
    }


    std::expected<std::string, BlobError> decompress_git_object() {
        std::vector<char> compressed((std::istreambuf_iterator<char>(file)),
                                    std::istreambuf_iterator<char>());

        z_stream strm;
        strm.next_in = reinterpret_cast<Bytef*>(compressed.data());
        strm.avail_in = compressed.size();

        // inflateInit2 avec 15+32 permet de gérer gzip/zlib
        if (inflateInit2(&strm, 15 + 32) != Z_OK)
                return std::unexpected(BlobError::InflateInitFailed);

        std::string decompressed;
        std::vector<char> buffer(4096);
        int ret;

        do {
            strm.next_out = reinterpret_cast<Bytef*>(buffer.data());
            strm.avail_out = buffer.size();
            ret = inflate(&strm, Z_NO_FLUSH);
            if (ret != Z_OK && ret != Z_STREAM_END)
                return std::unexpected(BlobError::ParseError);

            decompressed.append(buffer.data(), buffer.size() - strm.avail_out);
        } while (ret != Z_STREAM_END);

        inflateEnd(&strm);
        return decompressed;
    }

    std::expected<std::string_view, BlobError> remove_blob_prefix(std::string_view s) {
        constexpr std::string_view prefix = "blob ";
        if (s.starts_with(prefix)) {
            int i = prefix.size();
            for (; i < s.size() && std::isdigit(s[i]); ++i) {}

            if (i == s.size() 
                || i == prefix.size()
                || s[i++] != 0) {
                return std::unexpected(BlobError::ParseError);
            }
            return s.substr(i);
        }
    }

    int print() {
        if (auto value = decompress_git_object(); value.has_value()) {
            if (auto finals = remove_blob_prefix(*value); finals.has_value()) {
                std::cout << *finals;
                return EXIT_SUCCESS;
            }
        }
        return EXIT_FAILURE;
    }

private: 
    std::array<char, CHUNK_SIZE> arr;
    std::ifstream file;
    uint32_t size;
};