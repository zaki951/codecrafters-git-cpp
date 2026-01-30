#pragma once

#include <format>
#include "file.h"



struct Author {
    std::string name;
    std::string email;
};

/**
 * @brief Commit message payload helper.
 */
struct CommitMessage {
    std::string parent_sha;
    Author author;
    Author committer;
    std::string message;


    /**
     * @brief Serialize CommitMessage to Git commit body format.
     * @return Formatted commit message body.
     */
    std::string to_string() const {
        auto content =  std::format("parent {}\nauthor {} {} 0000 +0000\ncommitter {} {} 0000 +0000\n\n{}\n", 
            parent_sha, 
            author.name,
            author.email,
            committer.name,
            committer.email,
            message);
        return content;
    }
};



class CommitWriter {
public :
    CommitWriter() = default;
    CommitWriter(std::string treehash, std::string parent, std::string message) :
        treehash(std::move(treehash)),
        parent(std::move(parent)),
        message(std::move(message))
    {    

    }
    CommitWriter(std::string treehash, std::string message) :
        treehash(std::move(treehash)),
        parent(std::nullopt),
        message(std::move(message))
    {    

    }

    /**
     * @brief Build the full commit content with tree and message body.
     * @return Commit object content to be written as a git commit object.
     */
    std::string get_message_content() {
        auto p = parent.has_value() ? *parent : "0000000000000000000000000000000000000000";
        // TODO: check parent sie 
        CommitMessage msg {
            .parent_sha = p,
            .author = {"Victor Hugo", "victor.hugo@gmail.com"},
            .committer = {"Victor Hugo", "victor.hugo@gmail.com"},
            .message = message
        };

        auto content = msg.to_string();

        return std::format("tree {}\n{}", treehash ,content);
    }

    std::expected<std::string, GitObjectError>  write_file() {
        return FileWriter().write_file(COMMIT_PREFIX, get_message_content());
    }

    std::expected<std::string, GitObjectError>  write_file_into(const std::string& dir, const std::string& content) {
        if (!content.empty()) {
            return FileWriter(dir).write_file(COMMIT_PREFIX, content);
        } else {
            std::cerr << "content empty" << std::endl;
            return std::unexpected(GitObjectError::InvalidFileContent);
        }
    }

private:
    std::string treehash;
    std::optional<std::string> parent;
    std::string message;
};