#pragma once

#include <iostream>
#include <fstream>

#include <vector>
#include <future>
#include <sstream>
#include <iomanip>
#include "openssl/sha.h"
#include "error.h"

namespace crypto {

class Sha1 {
public:
    // On a File
    Sha1(const std::string& filename) {
        auto get_content = [&] {
            std::ifstream file(filename);
            if (!file) {
                throw FileErr(FileErr::FILE_NOT_FOUND);
            }

            std::vector<uint8_t> content((std::istreambuf_iterator<char>(file)),std::istreambuf_iterator<char>());
            std::vector<uint8_t> output(SHA_DIGEST_LENGTH);
    
            SHA1(content.data(), content.size(), output.data());
            return output;
        };
        output = std::move(std::async(std::launch::async, get_content));
    }
    // On a buffer
    Sha1(const std::vector<uint8_t>& input) {
        auto get_content = [&] {
            std::vector<uint8_t> output(SHA_DIGEST_LENGTH);
    
            SHA1(input.data(), input.size(), output.data());
            return output;
        };
        output = std::move(std::async(std::launch::async, get_content));
    }
    std::vector<uint8_t> get_data() {
        return output.get();
    }

    static std::string sha1_to_hex(const std::vector<uint8_t>& output) {
        std::ostringstream oss;
        oss << std::hex << std::setfill('0');
        for (uint8_t byte : output) {
            oss << std::setw(2) << static_cast<int>(byte);
        }
        return oss.str();
    }


private:
    std::future<std::vector<uint8_t>> output;
};

}