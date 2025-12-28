#pragma once

#include <vector>
#include "common.h"






inline void throw_if_invalid_it(const std::string::const_iterator& it, const std::string::const_iterator& end) {
    if (it == end) {
        throw std::runtime_error("Invalid Iterator");
    }
}

inline void throw_if_end(const std::string::const_iterator& it, const std::string::const_iterator &end) {
    if (it == end) {
        throw std::runtime_error("End reached");
    }
}

inline void expect_val(char a, char b) { 
    if (a != b) {
        throw std::runtime_error(std::format("Unexpected value {} != {}", a, b));
    }
}


inline void expect_and_consume(std::string::const_iterator& it, char b) {
    expect_val(*it, b);
    ++it;
}



void flush(std::string::const_iterator& it, const std::string::const_iterator& it2) {
    for (int i = 0; i < 4; ++i) {
        throw_if_end(it, it2);
        expect_and_consume(it, '0');
    } 
}


enum class PackFileService {
    GitUploadPack
};


std::optional<PackFileService> expect_packet_file_service(std::string_view s) {
    if (s == "git-upload-pack") {
        return PackFileService::GitUploadPack;
    }

    return std::nullopt;
}

struct PackFileHeader {
    PackFileService service;
};


struct PackFileCapabilities {
    std::string sha;
    std::string refname;
    std::vector<std::string> capabilities;
};

struct Ref {
    std::string sha;
    std::string name;
};

struct PacketFile {
    PackFileHeader header;
    PackFileCapabilities capa;
    std::vector<Ref> refs;


    std::optional<Ref> get_header() {
        std::string head_ref;

        for (auto& c : capa.capabilities) {
            constexpr std::string_view symref = "symref=";
            if (c.starts_with(symref)) {
                std::string head = c.substr(symref.size());
                if (!head.starts_with(capa.refname)) {
                    return std::nullopt;
                }
                head_ref = head.substr(capa.refname.size() + 1);         
                break;
            }
        } 

        if (head_ref.empty()) {
            return std::nullopt;
        }

        for (auto& ref : refs) {
            if (ref.name == head_ref) {
                return ref;
            }
        }
        return std::nullopt;
    }
};





std::optional<PackFileHeader> parse_refname_until(std::string::const_iterator& it, const std::string::const_iterator& end) {
    const std::string service_prefix = "service=";
    int i = 0;
    while (it != end && i < service_prefix.size()){
        if (service_prefix[i] != *it)  {
            std::cerr << "Expect service=" << std::endl;
            return std::nullopt;
        }
        ++it;
        ++i;
    }
    std::string service_name;
    while (it != end && *it != '\n') {
        service_name += *it;
        ++it;
    }
    if (auto name = expect_packet_file_service(service_name); name.has_value()) {
        PackFileHeader p;
        p.service = *name;
        expect_and_consume(it, '\n');
        return p;
    } else {
        std::cerr << "Unknown service" << std::endl;
        return std::nullopt;
    }
}


inline std::optional<int> parse_size(std::string::const_iterator& it, const std::string::const_iterator& end) {
    int size = 0;

    for (int i = 0; i < 4; ++i) {
        throw_if_invalid_it(it, end);
        char c = *it++;
        size <<= 4;
        if (c >= '0' && c <= '9') size |= (c - '0');
        else if (c >= 'a' && c <= 'f') size |= (c - 'a' + 10);
        else if (c >= 'A' && c <= 'F') size |= (c - 'A' + 10);
        else return std::nullopt;
    }
    return size;
}




inline std::optional<std::string> parse_hash(std::string::const_iterator& it, const std::string::const_iterator& end) {
    std::string s;

    for (int i = 0; i < 40; ++i) {
        throw_if_invalid_it(it, end);
        s += *it;
        it++;
    }

    if (s.size() != 40) {
        std::cerr << "Invalid hash" << std::endl;
        return std::nullopt;
    }
    return s; 
}


inline std::optional<std::string> parse_refname_until_nul(std::string::const_iterator& it, const std::string::const_iterator& end) {
    std::string s;

    while (it != end && *it != '\0') {
        s += *it;
        ++it;
    }

    return s; 
}


inline std::vector<std::string> parse_capabilities(std::string::const_iterator& it, const std::string::const_iterator& end) {
    std::vector<std::string> v;
    std::string s;
    while (it != end && *it != '\n') {
        if (*it == ' ') {
            v.push_back(s);
            s = "";
        } else {
            s += *it;
        }
        ++it;
    }
    if (!s.empty()) v.push_back(s);

    return v;
}

inline std::vector<Ref> parse_ref(std::string::const_iterator& it, const std::string::const_iterator& end
) {
    std::vector<Ref> refs;

    while (it != end) {
        // Stop at flush
        if (std::distance(it, end) >= 4 &&
            it[0]=='0' && it[1]=='0' && it[2]=='0' && it[3]=='0') {
            it += 4;
            break;
        }

        // Parse size
        auto size_opt = parse_size(it, end);
        if (!size_opt)
            throw std::runtime_error("Invalid ref packet size");

        int size = *size_opt;
        if (size < 4 + 40 + 2) // sha + space + \n
            throw std::runtime_error("Ref packet too small");

        auto payload_end = it + (size - 4);
        if (payload_end > end)
            throw std::runtime_error("Ref packet exceeds buffer");

        auto sha_opt = parse_hash(it, payload_end);
        if (!sha_opt)
            throw std::runtime_error("Invalid SHA in ref");

        expect_and_consume(it, ' ');

        std::string refname;
        while (it != payload_end && *it != '\n') {
            refname += *it;
            ++it;
        }
        expect_and_consume(it, '\n');

        refs.push_back(Ref{.sha = *sha_opt, .name = refname});

        if (it != payload_end)
            throw std::runtime_error("Ref packet misaligned");
    }

    return refs;
}






template <typename Opt>
inline void throw_if_none(Opt&& opt) {
    if (!opt) {
        throw std::runtime_error("");
    }
}


std::optional<PackFileCapabilities> parse_packfile_capabilities(std::string::const_iterator& it, const std::string::const_iterator& end) {
    auto size = parse_size(it, end);
    throw_if_none(size);
    if (*size < 4)
        return std::nullopt;

    auto payload_end = it + (*size - 4);
    if (payload_end > end) {
        return std::nullopt;
    }


    auto hash  = parse_hash(it, payload_end);
    throw_if_none(hash);
    expect_and_consume(it, ' ');

    auto refname = parse_refname_until_nul(it, payload_end);
    throw_if_none(refname);
    expect_and_consume(it, '\0');


    auto capabilities = parse_capabilities(it, payload_end);
    if (capabilities.size() == 0) {
    std::cerr << "No capabilities" << std::endl;
    return std::nullopt;
    }  

    PackFileCapabilities capa {
        .sha = *hash,
        .refname = *refname,
        .capabilities = capabilities
    };
    return capa;
}


std::optional<PacketFile> build_packetfile(const std::string& s) {
    // parse size
    std::string::const_iterator it = s.begin();
    auto size_header = parse_size(it, s.end());

    throw_if_none(size_header);
    if (*size_header < 4)
        return std::nullopt;

    expect_and_consume(it, '#');

    throw_if_invalid_it(it, s.end());
    expect_and_consume(it, ' ');
    throw_if_invalid_it(it, s.end());


    // Read the service
    // expect service=s
    

    auto payload_end = it + (*size_header - 4);
    if (payload_end > s.end()) {
        return std::nullopt;
    }

    auto header = parse_refname_until(it, payload_end);
    throw_if_none(header);

    throw_if_invalid_it(it, s.end());


    flush(it, s.end());
    // Now we can parse the capability
    auto capa = parse_packfile_capabilities(it, s.end());
    throw_if_none(capa);


    expect_and_consume(it, '\n');
    auto ref = parse_ref(it, s.end());

    if (ref.empty()) {
        return std::nullopt;
    }

    PacketFile packetFile {
        *header,
        *capa,
        ref
    };
    return packetFile;
} 