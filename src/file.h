#pragma once

#include <exception>
#include <cstdint>
#include <cstddef>
#include <zlib.h>
#include <iostream>
#include <vector>
#include <expected>
#include "error.h"
#include "crypto.h"
#include "common.h"
#include <cstring>
#include <filesystem>
#include <algorithm>


class FileWriter {
public:
    FileWriter()  {

    }

    std::expected<std::string, GitObjectError> write_file(const std::string& fileprefix, const std::string& uncompressed) {

        std::string blob_header = fileprefix + std::to_string(uncompressed.size()) + '\0';

        std::vector<uint8_t> blob_file;
        blob_file.reserve(blob_header.size() + uncompressed.size());

        blob_file.insert(blob_file.end(), blob_header.begin(), blob_header.end());
        blob_file.insert(blob_file.end(), uncompressed.begin(), uncompressed.end());

        crypto::Sha1 sha1(blob_file);

        auto s = sha1.get_data();
        auto hash = crypto::Sha1::sha1_to_hex(s);
        auto dir = std::string(GIT_OBJECT_PREFIX) + hash.substr(0, 2);
        mkdir_if_not_exit(dir);
        auto filename = dir + "/"+ hash.substr(2);
        
        std::ofstream out(filename, std::ios::binary);
        if (!out) {
            std::cerr << "Can't open the output file: " << filename << std::endl;
            return std::unexpected(GitObjectError::FileOpen);
        }

        if (auto file_content = compress_zlib(blob_file); file_content.has_value()) {
            out.write(reinterpret_cast<const char*>(file_content->data()), file_content->size());
            return hash;
        } 
        
        std::cerr << "Compression error!" << std::endl;
        return  std::unexpected(GitObjectError::Compression);
    }
    
    static std::expected<std::vector<uint8_t>, GitObjectError> compress_zlib(const std::vector<uint8_t>& input) {
        uLongf compressed_size = compressBound(input.size());
        std::vector<uint8_t> output(compressed_size);

        int res = compress2(output.data(), &compressed_size, input.data(), input.size(), Z_BEST_COMPRESSION);
        if (res != Z_OK) {
            return std::unexpected(GitObjectError::Compression);
        }

        output.resize(compressed_size);
        return output;
    }

    static void mkdir_if_not_exit(std::string_view dir) {
        namespace fs = std::filesystem;
        fs::path path_dir(dir);

        if (!fs::exists(path_dir)) {
            fs::create_directories(path_dir);
        }
    }
}; 

class FileReader {
public:
    FileReader() {}


    std::expected<std::string_view, GitObjectError> remove_prefix(std::string_view s, std::string_view prefix) {
        if (s.starts_with(prefix)) {
            int i = prefix.size();
            for (; i < s.size() && std::isdigit(s[i]); ++i) {}

            if (i == s.size() 
                || i == prefix.size()
                || s[i++] != 0) {
                return std::unexpected(GitObjectError::Parse);
            }
            return s.substr(i);
        }
        return std::unexpected(GitObjectError::Parse);
    }

    std::expected<std::string, GitObjectError> decompress_git_object(std::vector<char>& compressed) {    
        constexpr size_t BUFF_SIZE = 4096;
        z_stream strm {0};
        strm.next_in = reinterpret_cast<Bytef*>(compressed.data());
        strm.avail_in = compressed.size();

        // inflateInit2 avec 15+32 permet de gérer gzip/zlib
        if (inflateInit2(&strm, 15 + 32) != Z_OK)
            return std::unexpected(GitObjectError::InflateInit);

        std::string decompressed;
        std::vector<char> buffer(BUFF_SIZE);
        int ret;

        do {
            strm.next_out = reinterpret_cast<Bytef*>(buffer.data());
            strm.avail_out = buffer.size();
            ret = inflate(&strm, Z_NO_FLUSH);
            if (ret != Z_OK && ret != Z_STREAM_END)
                return std::unexpected(GitObjectError::Parse);

            decompressed.append(buffer.data(), buffer.size() - strm.avail_out);
        } while (ret != Z_STREAM_END);

        inflateEnd(&strm);
        return decompressed;
    }

    static std::string get_file_from_hash(std::string_view hash) {
        if (hash.size() < 3) {
            return "";
        } else {
            return std::string(GIT_OBJECT_PREFIX) +
                std::string(hash.substr(0, 2)) +
                "/" +
                std::string(hash.substr(2));
        }
    }
};