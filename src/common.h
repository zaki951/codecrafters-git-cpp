#pragma once

#include <iostream>
#include "error.h"
#include <print>


constexpr std::string_view GIT_OBJECT_PREFIX = ".git/objects/";



#define DBG(fmt, ...) \
    std::println("[{}:{}:{}] " fmt, __FILE_NAME__, __FUNCTION__, __LINE__ __VA_OPT__(,) __VA_ARGS__)
