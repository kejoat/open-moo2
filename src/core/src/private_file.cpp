// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// A file for one account (private_file.hpp): an access list with one entry on Windows, mode 0600 elsewhere.
#include "openmoo2/core/private_file.hpp"

#include <algorithm>
#include <cstddef>
#include <system_error>

#include "openmoo2/core/log.hpp"

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
// after windows.h, which they need
#include <aclapi.h>
#include <sddl.h>

#include <string>
#include <vector>
#else
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

#include <cerrno>
#endif

namespace openmoo2 {
namespace {

std::filesystem::path beside(const std::filesystem::path& file) {
    std::filesystem::path out = file;
    out += ".tmp";  // the name take_place() puts in the place of the file
    return out;
}

#if defined(_WIN32)

// The number (SID) of the account this program runs under; empty when Windows does not say. A copy of its own: what
// Windows answers holds a pointer into itself, which leads nowhere once the answer is copied or gone.
std::vector<std::uint8_t> own_account() {
    HANDLE token = nullptr;
    if (::OpenProcessToken(::GetCurrentProcess(), TOKEN_QUERY, &token) == 0) {
        return {};
    }
    DWORD size = 0;
    (void)::GetTokenInformation(token, TokenUser, nullptr, 0, &size);
    std::vector<std::uint8_t> user(size);
    const bool good = size != 0 && ::GetTokenInformation(token, TokenUser, user.data(), size, &size) != 0;
    ::CloseHandle(token);
    if (!good) {
        return {};
    }
    const PSID sid = reinterpret_cast<TOKEN_USER*>(user.data())->User.Sid;  // NOLINT(*-reinterpret-cast)
    std::vector<std::uint8_t> out(::GetLengthSid(sid));
    if (::CopySid(static_cast<DWORD>(out.size()), out.data(), sid) == 0) {
        return {};
    }
    return out;
}

// Makes the file with one entry in its access list: everything, for this account. "P": nothing comes from the folder.
bool write_ours(const std::filesystem::path& temp, std::span<const std::uint8_t> bytes) {
    std::vector<std::uint8_t> user = own_account();
    LPWSTR name = nullptr;
    if (user.empty() || ::ConvertSidToStringSidW(user.data(), &name) == 0) {
        return false;
    }
    const std::wstring list = L"D:P(A;;FA;;;" + std::wstring{name} + L")";
    ::LocalFree(name);
    PSECURITY_DESCRIPTOR rights = nullptr;
    if (::ConvertStringSecurityDescriptorToSecurityDescriptorW(list.c_str(), SDDL_REVISION_1, &rights, nullptr) == 0) {
        return false;
    }
    SECURITY_ATTRIBUTES ours{};
    ours.nLength = sizeof(ours);
    ours.lpSecurityDescriptor = rights;
    const HANDLE out = ::CreateFileW(temp.c_str(), GENERIC_WRITE, 0, &ours, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
    ::LocalFree(rights);
    if (out == INVALID_HANDLE_VALUE) {  // NOLINT(performance-no-int-to-ptr)
        return false;
    }
    DWORD written = 0;
    const bool good = ::WriteFile(out, bytes.data(), static_cast<DWORD>(bytes.size()), &written, nullptr) != 0 &&
                      written == bytes.size() && ::FlushFileBuffers(out) != 0;
    return ::CloseHandle(out) != 0 && good;
}

#else

bool write_ours(const std::filesystem::path& temp, std::span<const std::uint8_t> bytes) {
    constexpr mode_t kOurs = S_IRUSR | S_IWUSR;
    const int out = ::open(temp.c_str(), O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, kOurs);  // NOLINT(*-pro-type-vararg)
    if (out < 0) {
        return false;
    }
    std::size_t done = 0;
    while (done < bytes.size()) {
        const ssize_t n = ::write(out, bytes.data() + done, bytes.size() - done);
        if (n < 0 && errno == EINTR) {
            continue;
        }
        if (n <= 0) {
            break;
        }
        done += static_cast<std::size_t>(n);
    }
    const bool good = done == bytes.size() && ::fsync(out) == 0;
    return ::close(out) == 0 && good;
}

#endif

}  // namespace

std::optional<FileProblem> replace_private_file(const std::filesystem::path& file,
                                                std::span<const std::uint8_t> bytes) {
    const std::filesystem::path temp = beside(file);
    std::error_code ec;
    std::filesystem::remove(temp, ec);  // of a program that was killed; what stands there is never written into
    if (!write_ours(temp, bytes) || !only_ours(temp)) {
        OPENMOO2_LOG_DEBUG("core", "'{}': no file for this account alone can be made there", log::path_str(temp));
        std::filesystem::remove(temp, ec);
        return FileProblem::write;
    }
    return take_place(file);
}

#if defined(_WIN32)

bool only_ours(const std::filesystem::path& file) {
    std::vector<std::uint8_t> user = own_account();
    PACL list = nullptr;
    PSECURITY_DESCRIPTOR rights = nullptr;
    std::wstring name = file.wstring();
    if (user.empty() || ::GetNamedSecurityInfoW(name.data(), SE_FILE_OBJECT, DACL_SECURITY_INFORMATION, nullptr,
                                                nullptr, &list, nullptr, &rights) != ERROR_SUCCESS) {
        return false;
    }
    bool ours = list != nullptr && list->AceCount > 0;  // no list = everybody may, as on a disk without rights
    for (DWORD n = 0; ours && n < list->AceCount; ++n) {
        void* entry = nullptr;
        ours = ::GetAce(list, n, &entry) != 0 && static_cast<ACE_HEADER*>(entry)->AceType == ACCESS_ALLOWED_ACE_TYPE &&
               ::EqualSid(&static_cast<ACCESS_ALLOWED_ACE*>(entry)->SidStart, user.data()) != 0;
    }
    ::LocalFree(rights);
    return ours;
}

#else

bool only_ours(const std::filesystem::path& file) {
    struct stat there{};
    return ::stat(file.c_str(), &there) == 0 && there.st_uid == ::geteuid() && (there.st_mode & 077U) == 0;
}

#endif

}  // namespace openmoo2
