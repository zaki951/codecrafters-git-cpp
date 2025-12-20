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


    static std::array<std::byte, 20> hex_to_bytes_array(const std::string& hex) {

        if (hex.size() != 40) {
            throw std::invalid_argument("String len should be even");
        }

        std::array<std::byte, 20> result;

        for (size_t i = 0; i < result.size(); i ++) {
            std::byte byte = static_cast<std::byte>(
                std::stoi(hex.substr(i * 2, 2), nullptr, 16)
            );
            result[i] = byte;
        }

        return result;
    }

private:
    std::future<std::vector<uint8_t>> output;
};

}