#pragma once

#include <exception>
#include <cstdint>
#include <cstddef>
#include <zlib.h>
#include <iostream>
#include <array>
#include <expected>
#include "error.h"
#include "crypto.h"
#include "common.h"
#include "file.h"

class BlobReader : public FileReader {
public :
    BlobReader(std::string_view hash) : file (get_file_from_hash(hash).c_str(), std::ios::binary) {    

    }

    int print() {
        std::vector<char> compressed((std::istreambuf_iterator<char>(file)),std::istreambuf_iterator<char>());
        if (auto value = decompress_git_object(compressed); value.has_value()) {
            if (auto finals = remove_prefix(*value, "blob "); finals.has_value()) {
                std::cout << *finals;
                return EXIT_SUCCESS;
            }
        }
        return EXIT_FAILURE;
    }
private:
    std::ifstream file;
};



class BlobWriter : public FileWriter {
public :
    BlobWriter(std::string filename) : file(filename) {    
        if (!file) {
            throw FileErr(FileErr::FILE_NOT_FOUND);
        }
    }

    std::expected<std::string, GitObjectError>  write_file() {
        std::string uncompressed((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());

        return FileWriter().write_file("blob ", uncompressed);
    }
private:
    std::ifstream file;
};