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


/**
 * @brief Utility to write Git objects to the object store (.git/objects).
 *
 * Uses SHA1 to compute object names, compresses with zlib and writes files.
 */
class FileWriter {
public:
    /**
     * @brief Construct a FileWriter optionally targeting a different directory.
     * @param dir Directory prefix where objects will be stored (default: "")
     */
    FileWriter(std::string_view dir = "") : _dir(std::string(dir)) {
    }

    /**
     * @brief Write an object (prefix + content) into the object store.
     * @param fileprefix Object prefix like BLOB_PREFIX, TREE_PREFIX, COMMIT_PREFIX
     * @param uncompressed Uncompressed payload to store.
     * @return On success the hex SHA-1 of the object or an unexpected GitObjectError.
     */
    std::expected<std::string, GitObjectError> write_file(std::string_view fileprefix, std::string_view uncompressed) {

        std::string blob_header = std::string(fileprefix) + std::to_string(uncompressed.size()) + '\0';

        std::vector<uint8_t> blob_file;
        blob_file.reserve(blob_header.size() + uncompressed.size());

        blob_file.insert(blob_file.end(), blob_header.begin(), blob_header.end());
        blob_file.insert(blob_file.end(), uncompressed.begin(), uncompressed.end());

        crypto::Sha1 sha1(blob_file);

        auto s = sha1.get_data();
        auto hash = crypto::Sha1::sha1_to_hex(s);
        auto dir = std::string(GIT_OBJECT_PREFIX) + hash.substr(0, 2);
        if (!_dir.empty()) {
            dir = _dir + "/" + dir;
        }
        ensure_dir_exists(dir);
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
    
    /**
     * @brief Compress a buffer with zlib (best compression).
     * @param input Raw input bytes.
     * @return Compressed bytes or GitObjectError::Compression on error.
     */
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

    /**
     * @brief Ensure a directory exists, creating it (and parents) if necessary.
     * @param dir Path to ensure exists. If creation fails an error is printed.
     */
    static void ensure_dir_exists(std::string_view dir) {
        namespace fs = std::filesystem;
        fs::path path_dir(dir);

        if (fs::exists(path_dir)) {
            return;
        }

        try {
            fs::create_directories(path_dir);
        } catch (const fs::filesystem_error& e) {
            std::cerr << "Failed to create directory '" << dir << "': " << e.what() << std::endl;
        }
    }
private: 
    std::string _dir;
}; 

/**
 * @brief Utility to read and inspect Git objects stored in the object database.
 *
 * Provides helpers to decompress objects, validate headers and compute paths.
 */
class FileReader {
public:
    /**
     * @brief Default constructor.
     */
    FileReader() {}


    /**
     * @brief Print the payload of a decompressed object (after removing prefix).
     * @param compressed Compressed object bytes.
     * @param prefix Expected prefix to strip (e.g., BLOB_PREFIX).
     * @return EXIT_SUCCESS on success, EXIT_FAILURE otherwise.
     */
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

        return s.substr(i + 1); // start after the null separator
    }

    /**
     * @brief Decompress a git object buffer (handles zlib/gzip headers).
     * @param compressed Compressed bytes read from object file.
     * @return Decompressed string or GitObjectError on failure.
     */
    static std::expected<std::string, GitObjectError> decompress_git_object(std::vector<char>& compressed) {    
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
            if (ret != Z_OK && ret != Z_STREAM_END) {
                inflateEnd(&strm);
                return std::unexpected(GitObjectError::Parse);
            }

            decompressed.append(buffer.data(), buffer.size() - strm.avail_out);
        } while (ret != Z_STREAM_END);

        inflateEnd(&strm);
        return decompressed;
    }

    /**
     * @brief Build a filesystem path to an object from its hex SHA.
     * @param hash 40-character hexadecimal SHA-1.
     * @param dir_prefix Optional prefix directory (e.g., working dir) to prepend.
     * @return File path string or empty string if hash invalid.
     */
    static std::string get_file_from_hash(const std::string& hash, const std::string& dir_prefix = "") {
        if (hash.size() != 40) {
            return "";
        }
        const std::string base = std::string(GIT_OBJECT_PREFIX) +
            hash.substr(0, 2) +
            "/" +
            hash.substr(2);

        if (!dir_prefix.empty()) {
            namespace fs = std::filesystem;
            fs::path p = fs::path(dir_prefix) / base;
            return p.string();
        }
        return base;
    }


    /**
     * @brief Convert a 20-byte binary SHA to a 40-character hex string.
     * @param hash Binary SHA (20 bytes).
     * @return Hexadecimal string (lowercase, 40 chars).
     */
    static std::string hash_to_hex(const std::array<std::byte, 20>& hash) {
        std::ostringstream oss;
        oss << std::hex << std::setfill('0');

        for (std::byte b : hash) {
            oss << std::setw(2) << static_cast<int>(b);
        }

        return oss.str(); // 40 chars
    }
    
    /**
     * @brief Build a filesystem path to an object from its binary SHA.
     * @param hash 20-byte binary SHA-1.
     * @param dir_prefix Optional prefix directory to prepend.
     * @return File path string.
     */
    static std::string get_file_from_binary_hash(const std::array<std::byte, 20>& hash, const std::string& dir_prefix = "") {
        std::string s_hash = hash_to_hex(hash);
        const std::string base = std::string(GIT_OBJECT_PREFIX) +
            s_hash.substr(0, 2) +
            "/" +
            s_hash.substr(2);

        if (!dir_prefix.empty()) {
            namespace fs = std::filesystem;
            fs::path p = fs::path(dir_prefix) / base;
            return p.string();
        }
        return base;
    }
};