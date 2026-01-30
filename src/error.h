#pragma once


#include <iostream>


/**
 * @file error.h
 * @brief Error types and helpers used by the git implementation.
 */

/**
 * @class FileErr
 * @brief Exception thrown for file-related errors (wraps std::runtime_error).
 */
class FileErr : public std::runtime_error {
public:
    explicit FileErr(std::string_view msg) : std::runtime_error(std::string(msg)) {}

    /**
     * @brief Standard message for file-not-found errors.
     */
    static constexpr std::string_view FILE_NOT_FOUND = "file not found"; 

};


/**
 * @enum GitObjectError
 * @brief Errors that can occur while handling Git objects (decompression, parsing, I/O).
 */
enum class GitObjectError {
    InflateInit,
    Parse,
    Compression,
    FileOpen,
    InvalidFileMode,
    FileHexConversionError,
    InvalidFileContent
};

