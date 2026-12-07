#include <algorithm>
#include <array>
#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <map>
#include <memory>
#include <stdexcept>
#include <string>
#include <system_error>
#include <utility>
#include <vector>

#include <openssl/evp.h>
#include <sys/stat.h>
#include <unistd.h>

namespace fs = std::filesystem;
using Buffer = std::array<char, 65536>;

static struct stat file_info(const fs::path& path)
{
    struct stat info {};
    if (lstat(path.c_str(), &info) == -1)
        throw std::system_error(errno, std::generic_category(), path.string());
    if (!S_ISREG(info.st_mode))
        throw std::runtime_error(path.string() + ": файл перестал быть обычным");
    return info;
}

static bool same_contents_version(const struct stat& a, const struct stat& b)
{
    return a.st_dev == b.st_dev && a.st_ino == b.st_ino &&
           a.st_size == b.st_size && a.st_mtim.tv_sec == b.st_mtim.tv_sec &&
           a.st_mtim.tv_nsec == b.st_mtim.tv_nsec;
}

static std::ifstream open_file(const fs::path& path)
{
    std::ifstream file(path, std::ios::binary);
    if (!file)
        throw std::runtime_error(path.string() + ": не удалось открыть файл");
    return file;
}

static std::streamsize read_chunk(std::ifstream& file, Buffer& buffer)
{
    file.read(buffer.data(), buffer.size());
    if (file.bad() || (file.fail() && !file.eof()))
        throw std::runtime_error("ошибка чтения файла");
    return file.gcount();
}

static std::string sha1(const fs::path& path)
{
    auto file = open_file(path);
    std::unique_ptr<EVP_MD_CTX, decltype(&EVP_MD_CTX_free)> hash(
        EVP_MD_CTX_new(), EVP_MD_CTX_free);
    if (!hash || EVP_DigestInit_ex(hash.get(), EVP_sha1(), nullptr) != 1)
        throw std::runtime_error("не удалось инициализировать SHA-1");

    Buffer buffer;
    while (const auto size = read_chunk(file, buffer)) {
        if (EVP_DigestUpdate(hash.get(), buffer.data(), size) != 1)
            throw std::runtime_error("ошибка вычисления SHA-1");
    }

    unsigned char digest[EVP_MAX_MD_SIZE];
    unsigned int length;
    if (EVP_DigestFinal_ex(hash.get(), digest, &length) != 1)
        throw std::runtime_error("не удалось получить SHA-1");
    return std::string(reinterpret_cast<const char*>(digest), length);
}

static bool equal_files(const fs::path& first, const fs::path& second)
{
    auto a = open_file(first);
    auto b = open_file(second);
    Buffer left, right;
    for (;;) {
        const auto size = read_chunk(a, left);
        if (size != read_chunk(b, right) ||
            !std::equal(left.begin(), left.begin() + size, right.begin()))
            return false;
        if (size == 0)
            return true;
    }
}

static void replace_with_link(const fs::path& source, const fs::path& target)
{
    auto temp_dir = (target.parent_path() / ".hardlinks-XXXXXX").string();
    if (!mkdtemp(temp_dir.data()))
        throw std::system_error(errno, std::generic_category(), "mkdtemp");

    const fs::path link_path = fs::path(temp_dir) / "link";
    if (link(source.c_str(), link_path.c_str()) == -1) {
        const int error = errno;
        rmdir(temp_dir.c_str());
        throw std::system_error(error, std::generic_category(), "link");
    }
    if (rename(link_path.c_str(), target.c_str()) == -1) {
        const int error = errno;
        unlink(link_path.c_str());
        rmdir(temp_dir.c_str());
        throw std::system_error(error, std::generic_category(), "rename");
    }
    if (rmdir(temp_dir.c_str()) == -1)
        throw std::system_error(errno, std::generic_category(), "rmdir");
}

int main(int argc, char* argv[])
{
    if (argc != 2) {
        std::cerr << "Использование: " << argv[0] << " КАТАЛОГ\n";
        return 2;
    }

    try {
        std::vector<fs::path> paths;
        for (const auto& entry : fs::recursive_directory_iterator(argv[1])) {
            if (fs::is_regular_file(entry.symlink_status()))
                paths.push_back(entry.path());
        }
        std::sort(paths.begin(), paths.end());

        std::map<std::pair<dev_t, std::string>, std::vector<fs::path>> groups;
        int status = 0;
        for (const auto& path : paths) {
            try {
                const auto before = file_info(path);
                auto digest = sha1(path);
                if (!same_contents_version(before, file_info(path)))
                    throw std::runtime_error("файл изменился при хэшировании");

                auto& originals = groups[{before.st_dev, std::move(digest)}];
                bool found = false;
                for (const auto& original : originals) {
                    const auto source = file_info(original);
                    if (source.st_ino == before.st_ino && source.st_dev == before.st_dev) {
                        found = true;
                        break;
                    }
                    if (source.st_size != before.st_size || !equal_files(original, path))
                        continue;
                    if (!same_contents_version(source, file_info(original)) ||
                        !same_contents_version(before, file_info(path)))
                        throw std::runtime_error("файл изменился при сравнении");

                    replace_with_link(original, path);
                    std::cout << path << " -> " << original << '\n';
                    found = true;
                    break;
                }
                if (!found)
                    originals.push_back(path);
            } catch (const std::exception& error) {
                std::cerr << path << ": " << error.what() << '\n';
                status = 1;
            }
        }
        return status;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
