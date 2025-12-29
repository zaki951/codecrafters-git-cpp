#pragma once


#include <iostream>



class FileErr : public std::runtime_error {
public:
    explicit FileErr(std::string_view msg) : std::runtime_error(std::string(msg)) {}

    static constexpr std::string_view FILE_NOT_FOUND = "file not found"; 

};



enum class GitObjectError {
    InflateInit,
    Parse,
    Compression,
    FileOpen,
    InvalidFileMode,
    FileHexConversionError,
    InvalidFileContent
};

