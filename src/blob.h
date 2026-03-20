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

class BlobReader {
public:
    BlobReader(const std::string& hash) :
        file(FileReader::get_file_from_hash(hash).c_str(), std::ios::binary) {
    }

    int print() {
        std::vector<char> compressed((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
        return FileReader::print(compressed, BLOB_PREFIX);
    }

private:
    std::ifstream file;
};


class BlobWriter {
public:
    BlobWriter() : file(std::nullopt) {}

    BlobWriter(std::string filename) : file(filename) {
        if (!file) {
            throw FileErr(FileErr::FILE_NOT_FOUND);
        }
    }

    std::expected<std::string, GitObjectError> write_file() {
        if (file.has_value()) {
            std::string uncompressed((std::istreambuf_iterator<char>(*file)), std::istreambuf_iterator<char>());
            return FileWriter().write_file(BLOB_PREFIX, uncompressed);
        } else {
            return std::unexpected(GitObjectError::InvalidFileContent);
        }
    }

    std::expected<std::string, GitObjectError> write_file_into(const std::string& dir, const std::string& content) {
        return FileWriter(dir).write_file(BLOB_PREFIX, content);
    }

private:
    std::optional<std::ifstream> file;
};
