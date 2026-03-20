#pragma once

#include <exception>
#include <cstdint>
#include <cstddef>
#include <zlib.h>
#include <iostream>
#include <fstream>
#include <vector>
#include <expected>
#include <limits>
#include <sstream>
#include <iomanip>
#include "error.h"
#include "crypto.h"
#include "common.h"
#include <cstring>
#include <filesystem>
#include <algorithm>


class FileWriter {
public:
    FileWriter(std::string_view dir = "") : _dir(std::string(dir)) {}

    std::expected<std::string, GitObjectError> write_file(std::string_view fileprefix, std::string_view uncompressed) {
        std::string blob_header = std::string(fileprefix) + std::to_string(uncompressed.size()) + '\0';

        std::vector<uint8_t> blob_file;
        blob_file.reserve(blob_header.size() + uncompressed.size());
        blob_file.insert(blob_file.end(), blob_header.begin(), blob_header.end());
        blob_file.insert(blob_file.end(), uncompressed.begin(), uncompressed.end());

        crypto::Sha1 sha1(blob_file);
        auto s    = sha1.get_data();
        auto hash = crypto::Sha1::sha1_to_hex(s);
        auto dir  = std::string(GIT_OBJECT_PREFIX) + hash.substr(0, 2);

        if (!_dir.empty()) {
            dir = _dir + "/" + dir;
        }

        ensure_dir_exists(dir);
        auto filename = dir + "/" + hash.substr(2);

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
        return std::unexpected(GitObjectError::Compression);
    }

    static std::expected<std::vector<uint8_t>, GitObjectError> compress_zlib(const std::vector<uint8_t>& input) {
        if (input.size() > static_cast<size_t>(std::numeric_limits<uLongf>::max())) {
            return std::unexpected(GitObjectError::Compression);
        }

        uLongf compressed_size = compressBound(static_cast<uLong>(input.size()));
        std::vector<uint8_t> output(compressed_size);

        int res = compress2(output.data(), &compressed_size,
                            input.data(), static_cast<uLong>(input.size()), Z_BEST_COMPRESSION);
        if (res != Z_OK) {
            return std::unexpected(GitObjectError::Compression);
        }

        output.resize(compressed_size);
        return output;
    }

    static void ensure_dir_exists(std::string_view dir) {
        namespace fs = std::filesystem;
        fs::path path_dir(dir);

        if (fs::exists(path_dir)) return;

        try {
            fs::create_directories(path_dir);
        } catch (const fs::filesystem_error& e) {
            std::cerr << "Failed to create directory '" << dir << "': " << e.what() << std::endl;
        }
    }

private:
    std::string _dir;
};


class FileReader {
public:
    FileReader() {}

    static int print(std::vector<char>& compressed, std::string_view prefix) {
        if (auto value = FileReader::decompress_git_object(compressed); value.has_value()) {
            if (auto finals = FileReader::remove_prefix(*value, prefix); finals.has_value()) {
                std::cout << *finals;
                return EXIT_SUCCESS;
            }
        }
        return EXIT_FAILURE;
    }

    static std::expected<std::string_view, GitObjectError> remove_prefix(std::string_view s, std::string_view prefix) {
        if (prefix.empty()) return s;
        if (!s.starts_with(prefix)) return std::unexpected(GitObjectError::Parse);

        size_t i = prefix.size();
        while (i < s.size() && std::isdigit(static_cast<unsigned char>(s[i]))) ++i;
        if (i >= s.size() || i == prefix.size() || s[i] != '\0')
            return std::unexpected(GitObjectError::Parse);

        return s.substr(i + 1);
    }

    static std::expected<std::string, GitObjectError> decompress_git_object(std::vector<char>& compressed) {
        constexpr size_t BUFF_SIZE = 4096;
        z_stream strm{0};
        strm.next_in  = reinterpret_cast<Bytef*>(compressed.data());
        strm.avail_in = compressed.size();

        // inflateInit2 with 15+32 handles both zlib and gzip headers
        if (inflateInit2(&strm, 15 + 32) != Z_OK)
            return std::unexpected(GitObjectError::InflateInit);

        std::string decompressed;
        std::vector<char> buffer(BUFF_SIZE);
        int ret;

        do {
            strm.next_out  = reinterpret_cast<Bytef*>(buffer.data());
            strm.avail_out = buffer.size();
            ret = inflate(&strm, Z_NO_FLUSH);
            if (ret != Z_OK && ret != Z_STREAM_END) {
                inflateEnd(&strm);
                return std::unexpected(GitObjectError::Parse);
            }
            decompressed.append(buffer.data(), buffer.size() - strm.avail_out);
        } while (ret != Z_STREAM_END);

        inflateEnd(&strm);
        return decompressed;
    }

    static std::string get_file_from_hash(const std::string& hash, const std::string& dir_prefix = "") {
        if (hash.size() != 40) {
            return "";
        }
        const std::string base = std::string(GIT_OBJECT_PREFIX) +
            hash.substr(0, 2) + "/" + hash.substr(2);

        if (!dir_prefix.empty()) {
            namespace fs = std::filesystem;
            return (fs::path(dir_prefix) / base).string();
        }
        return base;
    }

    static std::string hash_to_hex(const std::array<std::byte, 20>& hash) {
        std::ostringstream oss;
        oss << std::hex << std::setfill('0');
        for (std::byte b : hash) {
            oss << std::setw(2) << static_cast<int>(b);
        }
        return oss.str();
    }

    static std::string get_file_from_binary_hash(const std::array<std::byte, 20>& hash, const std::string& dir_prefix = "") {
        std::string s_hash = hash_to_hex(hash);
        const std::string base = std::string(GIT_OBJECT_PREFIX) +
            s_hash.substr(0, 2) + "/" + s_hash.substr(2);

        if (!dir_prefix.empty()) {
            namespace fs = std::filesystem;
            return (fs::path(dir_prefix) / base).string();
        }
        return base;
    }
};
