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

/**
 * @class Sha1
 * @brief Helper to compute SHA-1 either from a file or from an in-memory buffer.
 *
 * The computation runs asynchronously using std::async and the result can be
 * retrieved with get_data().
 */
class Sha1 {
public:
    /**
     * @brief Construct and compute SHA-1 from a file path.
     * @param filename Path to input file. Throws FileErr if file cannot be opened.
     */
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
    /**
     * @brief Construct and compute SHA-1 from a memory buffer.
     * @param input Buffer to hash.
     */
    Sha1(const std::vector<uint8_t>& input) {
        auto get_content = [&] {
            std::vector<uint8_t> output(SHA_DIGEST_LENGTH);
    
            SHA1(input.data(), input.size(), output.data());
            return output;
        };
        output = std::move(std::async(std::launch::async, get_content));
    }

    /**
     * @brief Get the computed SHA-1 bytes.
     * @return Vector of 20 bytes with the digest.
     */
    std::vector<uint8_t> get_data() {
        return output.get();
    }

    /**
     * @brief Convert SHA-1 bytes to a hexadecimal string.
     */
    static std::string sha1_to_hex(const std::vector<uint8_t>& output) {
        std::ostringstream oss;
        oss << std::hex << std::setfill('0');
        for (uint8_t byte : output) {
            oss << std::setw(2) << static_cast<int>(byte);
        }
        return oss.str();
    }

    /**
     * @brief Convert a 40-digit hex string into a 20-byte array.
     * @throws std::invalid_argument if the input is not 40 characters.
     */
    static std::array<std::byte, 20> hex_to_bytes_array(const std::string& hex) {

        if (hex.size() != 40) {
            throw std::invalid_argument("String len should be 40 hex chars");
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