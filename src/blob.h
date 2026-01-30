#pragma once

#include <exception>
#include <cstdint>
#include <cstddef>
#include <optional>
#include <zlib.h>
#include <iostream>
#include <array>
#include <expected>
#include "error.h"
#include "crypto.h"
#include "common.h"
#include "file.h"

/**
 * @brief Reader for blob objects (reads compressed object file and prints payload).
 */
class BlobReader  {
public :
    /**
     * @brief Construct a BlobReader from a hex SHA-1 string.
     * @param hash 40-character hexadecimal SHA-1.
     */
    BlobReader(const std::string& hash) : 
        file (FileReader::get_file_from_hash(hash).c_str(), std::ios::binary) {    
        }

    /**
     * @brief Decompress and print the blob payload.
     * @return EXIT_SUCCESS on success.
     */
    int print() {
        std::vector<char> compressed((std::istreambuf_iterator<char>(file)),std::istreambuf_iterator<char>());
        return FileReader::print(compressed, BLOB_PREFIX);
    }
private:
    std::ifstream file;
};



/**
 * @brief Writer helper for blob objects (wraps FileWriter for blob prefix).
 */
class BlobWriter {
public :
    BlobWriter() : file(std::nullopt){};
    /**
     * @brief Construct a BlobWriter reading content from a file.
     * @param filename Path to input file.
     * @throws FileErr if file cannot be opened.
     */
    BlobWriter(std::string filename) : file(filename) {    
        if (!file) {
            throw FileErr(FileErr::FILE_NOT_FOUND);
        }
    }

    /**
     * @brief Read the input file and store it as a blob object.
     * @return Hex SHA-1 on success or GitObjectError on failure.
     */
    std::expected<std::string, GitObjectError>  write_file() {
        if (file.has_value()) {
            std::string uncompressed((std::istreambuf_iterator<char>(*file)), std::istreambuf_iterator<char>());
            return FileWriter().write_file(BLOB_PREFIX, uncompressed);
        } else {
            return std::unexpected(GitObjectError::InvalidFileContent);
        }
    }
    /**
     * @brief Write content directly into object store under a directory.
     */
    std::expected<std::string, GitObjectError>  write_file_into(const std::string& dir, const std::string& content) {
        return FileWriter(dir).write_file(BLOB_PREFIX, content);
    }

private:
    std::optional<std::ifstream> file;
};