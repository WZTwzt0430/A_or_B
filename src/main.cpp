/*
    A_or_B is a Windows console program and experimental game project.
    Copyright (C) 2026 WZT

    This program is free software: you can redistribute it and/or modify
    it under the terms of the GNU General Public License as published by
    the Free Software Foundation, either version 3 of the License, or
    (at your option) any later version.

    This program is distributed in the hope that it will be useful,
    but WITHOUT ANY WARRANTY; without even the implied warranty of
    MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
    GNU General Public License for more details.

    You should have received a copy of the GNU General Public License
    along with this program.  If not, see <https://gnu.net.cn/licenses/>.

    Developer e-mail:2484896217@qq.com
*/
/*
    A_or_B 是一个 Windows 控制台程序和实验性游戏项目。
    版权所有 (C) 2026 WZT  

    本程序是自由软件：您可以在遵守自由软件基金会发布的 GNU 通用公共许可证的条款下重新分发和/或修改本程序，版本为 3，或者（根据您的选择）任何更高版本。

    本程序的发布旨在希望它能有所帮助，但不提供任何担保；甚至没有适销性或适合特定用途的隐含担保。有关更多详细信息，请参阅 GNU 通用公共许可证。

    您应该已经收到随本程序一起提供的 GNU 通用公共许可证的副本。如果没有，请参阅 <https://gnu.net.cn/licenses/>。

    开发者邮箱：2484896217@qq.com
*/
/*
    宿主程序。2026-10-17 起业务逻辑全部移入 aorb_core.dll：
      关卡数据、剧情推进、存档读写都在 DLL 里，
      本文件只负责 显示、按键、许可证提示、日志落盘。
*/
//使用C++20标准编译
//我并没有打算做跨平台移植，所以只在 Windows 下测试过。其他平台请自行修改代码。
#define NOMINMAX
#include <iostream>
#include <string>
#include <cstdlib>
#include <cctype>
#include <climits>
#include <charconv>
#include <algorithm>
#include <array>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <vector>
#include <conio.h>
#include <Windows.h>
#include <shellapi.h>
#include <winhttp.h>
#include <bcrypt.h>
#include "json.hpp"
#include "aorb_core.h"
#include "aorb_log.h"
#include "host_logger.h"
#include "console_color.h"
#include "version.generated.h"   // 由 scripts\build.bat 生成到 build\，编译时经 /I"build" 找到
#pragma comment(lib, "user32.lib")
#pragma comment(lib, "shell32.lib")
#pragma comment(lib, "winhttp.lib")
#pragma comment(lib, "bcrypt.lib")
using namespace console_color;
using namespace host_log;
namespace ver = aorb_version;
using json = nlohmann::json;

std::string SeparatorLine = std::string(65, '-');

namespace {

constexpr int kEsc = 27;

void printWarrantyNotice() {
    std::cout
        << "\nGPL-3.0 第15节：无担保\n"
        << "本程序按“现状”提供，不提供任何明示或默示担保，包括适销性或适合特定用途的担保。\n"
        << "使用和传播本程序的风险由使用者承担；除法律要求或书面承诺外，相关权利人不承担因使用本程序造成的损失。\n"
        << "以上为条款要点摘要，完整内容请查阅 GPL-3.0：\n"
        << "https://gnu.net.cn/licenses/\n\n";
}

void printLicenseConditions() {
    std::cout
        << "\nGPL-3.0 许可条件摘要\n"
        << "您可以在 GPL-3.0 许可范围内运行、修改和再分发本程序。\n"
        << "再分发时应保留版权与许可证声明，并向接收者提供 GPL-3.0 许可证副本。\n"
        << "分发修改版本时，应标明修改；分发可执行版本时，还须按 GPL-3.0 的要求提供对应源代码或有效的源代码获取方式。\n"
        << "完整条件取决于具体分发方式，请查阅 GPL-3.0 全文：\n"
        << "https://gnu.net.cn/licenses/\n\n";
}

void showLicensePrompt() {
    std::cout
        << "A_or_B 版权所有 (C) 2026 WZT\n"
        << "本程序不提供任何担保；输入 show w 查看无担保说明。\n"
        << "本程序是自由软件，欢迎您在遵守相关条件的前提下再分发；输入 show c 查看 GPL-3.0 许可条件。\n";

    std::string command;
    while (true) {
        std::cout << "输入 show w、show c，或直接按回车继续\n>";
        if (!std::getline(std::cin, command) || command.empty()) {
            return;
        }
        info("input","在版权信息界面输入了 %s",command);
        if (command == "show w") {
            printWarrantyNotice();
        } else if (command == "show c") {
            printLicenseConditions();
        } else {
            std::cout << "未知命令。请输入 show w、show c，或直接按回车继续。\n";
        }
    }
}

// 显示当前场景的标题行与正文
void showScene() {
    color(135, 206, 235);
    std::cout << aorb_scene_label() << "   " << aorb_scene_title() << std::endl;
    resetColor();

    std::cout << SeparatorLine << std::endl;
    std::cout << aorb_scene_content() << std::endl;
    std::cout << SeparatorLine << std::endl;
}

// 显示选项。返回选项数量。
int showChoices() {
    const int n = aorb_choice_count();
    for (int i = 0; i < n; ++i) {
        std::cout << "  " << aorb_choice_key(i)
                  << ". " << aorb_choice_text(i) << std::endl;
    }
    if (n > 0) {
        std::cout << "  ESC. 退出游戏" << std::endl;
    }
    return n;
}

// 等玩家按键。返回选中的索引，或 -1 表示按了 ESC。
int waitChoice(int n) {
    while (true) {
        const int raw = _getch();
        if (raw == kEsc) {
            info("host", "按下 ESC，打开退出确认；场景=%s",
                           aorb_current_scene());
            return -1;
        }

        const char c = static_cast<char>(std::toupper(static_cast<unsigned char>(raw)));
        for (int i = 0; i < n; ++i) {
            const char* k = aorb_choice_key(i);
            if (k != nullptr && k[0] == c) {
                info("host", "选项输入：场景=%s 按键=%c 序号=%d 内容=%s",
                               aorb_current_scene(), c, i, aorb_choice_text(i));
                return i;
            }
        }
        warn("host", "无效选项按键='%c' 键码=%d 场景=%s",
                       raw >= 32 && raw <= 126 ? raw : '?', raw,
                       aorb_current_scene());
        std::cout << "无效按键，请重新选择\n";
    }
}

// 退出确认。返回 true = 真的退出。
bool askQuit() {
    std::cout << "\n确定要退出游戏吗？\n"
              << "  1. 保存并退出\n"
              << "  2. 直接退出（不保存）\n"
              << "  3. 继续游戏\n"
              << "请选择 (1/2/3)>\n";
    while (true) {
        std::cout.flush();
        const int c = _getch();
        info("host", "退出确认菜单按键='%c' 键码=%d 场景=%s",
                       c >= 32 && c <= 126 ? c : '?', c, aorb_current_scene());
        if (c == kEsc) {
            info("host", "按下 ESC 取消退出，返回游戏");
            clearScreen();
            return false;
        }
        if (c == '1') {
            std::cout << "1\n";
            const int saveResult = aorb_save_write(1); // 正式存档，clean = 1
            info("host", "选择保存并退出：存档结果=%d", saveResult);
            std::cout << "已保存，下次可从这一关继续\n";
            return true;
        }
        if (c == '2') {
            std::cout << "2\n";
            const int clearResult = aorb_save_clear();
            info("host", "选择不保存直接退出：清除存档结果=%d", clearResult);
            std::cout << "未保存\n";
            return true;
        }
        if (c == '3') {
            std::cout << "3\n";
            info("host", "选择继续游戏");
            clearScreen();
            return false;
        }
        warn("host", "退出确认菜单按键无效，等待重新选择");
    }
}

struct ParsedVersion {
    std::vector<unsigned long long> numbers;
    std::string prerelease;
};

bool parseVersion(std::string value, ParsedVersion& parsed) {
    parsed.numbers.clear();
    parsed.prerelease.clear();
    if (!value.empty() && (value[0] == 'v' || value[0] == 'V'))
        value.erase(value.begin());

    const std::size_t suffix = value.find_first_of("_-");
    const std::string numberPart = value.substr(0, suffix);
    if (suffix != std::string::npos) {
        parsed.prerelease = value.substr(suffix + 1);
        if (parsed.prerelease.empty()) return false;
    }
    if (numberPart.empty() || numberPart.back() == '.') return false;

    std::size_t start = 0;
    while (start < numberPart.size()) {
        const std::size_t end = numberPart.find('.', start);
        const std::size_t count = (end == std::string::npos ? numberPart.size() : end) - start;
        if (count == 0) return false;

        unsigned long long part = 0;
        const char* first = numberPart.data() + start;
        const char* last = first + count;
        const auto result = std::from_chars(first, last, part);
        if (result.ec != std::errc() || result.ptr != last) return false;
        parsed.numbers.push_back(part);

        if (end == std::string::npos) break;
        start = end + 1;
    }
    return !parsed.numbers.empty();
}

int compareVersions(const ParsedVersion& left, const ParsedVersion& right) {
    const std::size_t count = std::max(left.numbers.size(), right.numbers.size());
    for (std::size_t i = 0; i < count; ++i) {
        const unsigned long long a = i < left.numbers.size() ? left.numbers[i] : 0;
        const unsigned long long b = i < right.numbers.size() ? right.numbers[i] : 0;
        if (a != b) return a < b ? -1 : 1;
    }

    if (left.prerelease.empty() != right.prerelease.empty())
        return left.prerelease.empty() ? 1 : -1;

    std::string a = left.prerelease;
    std::string b = right.prerelease;
    std::transform(a.begin(), a.end(), a.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    std::transform(b.begin(), b.end(), b.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    if (a == b) return 0;
    return a < b ? -1 : 1;
}

struct WinHttpHandle {
    HINTERNET value;

    explicit WinHttpHandle(HINTERNET handle) : value(handle) {}
    ~WinHttpHandle() {
        if (value != nullptr) WinHttpCloseHandle(value);
    }

    WinHttpHandle(const WinHttpHandle&) = delete;
    WinHttpHandle& operator=(const WinHttpHandle&) = delete;

    HINTERNET get() const { return value; }
};

struct UpdateEndpoint {
    const wchar_t* host;
    const wchar_t* path;
    const char* label;
};

const UpdateEndpoint kUpdateEndpoints[] = {
    {L"api.github.com",
     L"/repos/WZTwzt0430/A_or_B/releases?per_page=10", "GitHub"},
    {L"ghfast.top",
     L"/https://api.github.com/repos/WZTwzt0430/A_or_B/releases?per_page=10",
     "ghfast"},
    {L"ghproxy.net",
     L"/https://api.github.com/repos/WZTwzt0430/A_or_B/releases?per_page=10",
     "ghproxy"},
    {L"github.moeyy.xyz",
     L"/https://api.github.com/repos/WZTwzt0430/A_or_B/releases?per_page=10",
     "moeyy"}
};

bool httpGet(const UpdateEndpoint& endpoint, std::string& body, std::string& error) {
    WinHttpHandle session(WinHttpOpen(
        L"A_or_B update checker", WINHTTP_ACCESS_TYPE_DEFAULT_PROXY,
        WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0));
    if (session.get() == nullptr) {
        error = "初始化网络会话失败，系统错误码：" + std::to_string(GetLastError());
        return false;
    }
    if (!WinHttpSetTimeouts(session.get(), 2500, 2500, 3000, 3000)) {
        error = "设置网络超时失败，系统错误码：" + std::to_string(GetLastError());
        return false;
    }

    WinHttpHandle connection(WinHttpConnect(
        session.get(), endpoint.host, INTERNET_DEFAULT_HTTPS_PORT, 0));
    if (connection.get() == nullptr) {
        error = "连接更新服务器失败，系统错误码：" + std::to_string(GetLastError());
        return false;
    }

    WinHttpHandle request(WinHttpOpenRequest(
        connection.get(), L"GET", endpoint.path, nullptr,
        WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, WINHTTP_FLAG_SECURE));
    if (request.get() == nullptr) {
        error = "创建更新请求失败，系统错误码：" + std::to_string(GetLastError());
        return false;
    }

    const wchar_t* headers = L"Accept: application/vnd.github+json\r\n";
    if (!WinHttpSendRequest(request.get(), headers, static_cast<DWORD>(-1L),
                            WINHTTP_NO_REQUEST_DATA, 0, 0, 0) ||
        !WinHttpReceiveResponse(request.get(), nullptr)) {
        error = "请求版本信息失败，系统错误码：" + std::to_string(GetLastError());
        return false;
    }

    DWORD status = 0;
    DWORD statusSize = sizeof(status);
    if (!WinHttpQueryHeaders(
            request.get(), WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
            WINHTTP_HEADER_NAME_BY_INDEX, &status, &statusSize, WINHTTP_NO_HEADER_INDEX)) {
        error = "读取 HTTP 状态码失败，系统错误码：" + std::to_string(GetLastError());
        return false;
    }
    if (status != 200) {
        error = "服务器返回 HTTP 状态码：" + std::to_string(status);
        return false;
    }

    constexpr std::size_t kMaxResponseBytes = 4 * 1024 * 1024;
    body.clear();
    while (true) {
        DWORD available = 0;
        if (!WinHttpQueryDataAvailable(request.get(), &available)) {
            error = "读取响应长度失败，系统错误码：" + std::to_string(GetLastError());
            return false;
        }
        if (available == 0) break;
        if (body.size() + available > kMaxResponseBytes) {
            error = "版本信息响应超过大小限制";
            return false;
        }

        std::vector<char> buffer(available);
        DWORD received = 0;
        if (!WinHttpReadData(request.get(), buffer.data(), available, &received)) {
            error = "读取版本信息失败，系统错误码：" + std::to_string(GetLastError());
            return false;
        }
        body.append(buffer.data(), received);
    }
    if (body.empty()) {
        error = "更新服务器返回了空响应";
        return false;
    }
    return true;
}

struct UpdateRelease {
    std::string tag;
    std::string pageUrl;
    std::string updaterUrl;
    std::string updaterDigest;
    const char* source = "";
};

bool isExpectedReleaseUrl(const std::string& url, const char* suffix) {
    const std::string prefix =
        std::string("https://github.com/WZTwzt0430/A_or_B/") + suffix;
    return url.compare(0, prefix.size(), prefix) == 0;
}

bool fetchLatestRelease(UpdateRelease& release, bool& hasRelease, std::string& error) {
    std::string lastError;
    for (const UpdateEndpoint& endpoint : kUpdateEndpoints) {
        std::cout << "  正在尝试 " << endpoint.label << "...\n";
        std::cout.flush();
        std::string body;
        if (!httpGet(endpoint, body, lastError)) {
            warn("更新", "%s 更新查询失败：%s", endpoint.label, lastError.c_str());
            continue;
        }

        try {
            const json releases = json::parse(body);
            if (!releases.is_array()) {
                lastError = "版本信息格式错误（预期为 JSON 数组）";
                continue;
            }
            if (releases.empty()) {
                hasRelease = false;
                return true;
            }

            bool sawPublishedRelease = false;
            for (const json& item : releases) {
                if (!item.is_object() || item.value("draft", false)) continue;
                sawPublishedRelease = true;

                const std::string tag = item.value("tag_name", std::string());
                const std::string pageUrl = item.value("html_url", std::string());
                if (tag.empty() ||
                    !isExpectedReleaseUrl(pageUrl, "releases/tag/")) {
                    lastError = "版本信息缺少必要字段或下载链接不合法";
                    continue;
                }

                release.tag = tag;
                release.pageUrl = pageUrl;
                release.source = endpoint.label;

                if (item.contains("assets") && item["assets"].is_array()) {
                    for (const json& asset : item["assets"]) {
                        if (!asset.is_object()) continue;
                        const std::string name = asset.value("name", std::string());
                        const std::string url =
                            asset.value("browser_download_url", std::string());
                        const std::string suffix = "-updatesetup.exe";
                        if (name.size() >= suffix.size() &&
                            name.compare(name.size() - suffix.size(), suffix.size(), suffix) == 0 &&
                            isExpectedReleaseUrl(url, "releases/download/")) {
                            release.updaterUrl = url;
                            release.updaterDigest = asset.value("digest", std::string());
                            break;
                        }
                    }
                }

                hasRelease = true;
                return true;
            }

            if (!sawPublishedRelease) {
                hasRelease = false;
                return true;
            }
        } catch (const json::exception&) {
            lastError = "版本信息 JSON 解析失败，请稍后重试";
        }
    }

    error = lastError.empty() ? "所有更新源均不可用" : lastError;
    return false;
}

bool utf8ToWide(const std::string& value, std::wstring& result) {
    if (value.empty() || value.size() > static_cast<std::size_t>(INT_MAX))
        return false;

    const int size = static_cast<int>(value.size());
    const int required = MultiByteToWideChar(
        CP_UTF8, MB_ERR_INVALID_CHARS, value.data(), size, nullptr, 0);
    if (required <= 0) return false;

    result.resize(static_cast<std::size_t>(required));
    return MultiByteToWideChar(
        CP_UTF8, MB_ERR_INVALID_CHARS, value.data(), size,
        &result[0], required) == required;
}

class Sha256Hasher {
    BCRYPT_ALG_HANDLE algorithm_ = nullptr;
    BCRYPT_HASH_HANDLE hash_ = nullptr;
    std::vector<UCHAR> object_;

public:
    ~Sha256Hasher() {
        if (hash_ != nullptr) BCryptDestroyHash(hash_);
        if (algorithm_ != nullptr) BCryptCloseAlgorithmProvider(algorithm_, 0);
    }

    bool begin(std::string& errorMessage) {
        NTSTATUS status = BCryptOpenAlgorithmProvider(
            &algorithm_, BCRYPT_SHA256_ALGORITHM, nullptr, 0);
        if (status < 0) {
            errorMessage = "初始化 SHA-256 校验失败";
            return false;
        }

        DWORD objectSize = 0;
        DWORD resultSize = 0;
        status = BCryptGetProperty(
            algorithm_, BCRYPT_OBJECT_LENGTH, reinterpret_cast<PUCHAR>(&objectSize),
            sizeof(objectSize), &resultSize, 0);
        if (status < 0) {
            errorMessage = "读取 SHA-256 校验参数失败";
            return false;
        }

        object_.resize(objectSize);
        status = BCryptCreateHash(
            algorithm_, &hash_, object_.data(), objectSize, nullptr, 0, 0);
        if (status < 0) {
            errorMessage = "创建 SHA-256 校验器失败";
            return false;
        }
        return true;
    }

    bool update(const char* data, DWORD size, std::string& errorMessage) {
        if (BCryptHashData(
                hash_, reinterpret_cast<PUCHAR>(const_cast<char*>(data)), size, 0) < 0) {
            errorMessage = "计算 SHA-256 校验值失败";
            return false;
        }
        return true;
    }

    bool finish(std::string& digest, std::string& errorMessage) {
        std::array<UCHAR, 32> bytes{};
        if (BCryptFinishHash(hash_, bytes.data(), static_cast<ULONG>(bytes.size()), 0) < 0) {
            errorMessage = "完成 SHA-256 校验失败";
            return false;
        }

        static const char hex[] = "0123456789abcdef";
        digest.clear();
        digest.reserve(bytes.size() * 2);
        for (UCHAR byte : bytes) {
            digest.push_back(hex[byte >> 4]);
            digest.push_back(hex[byte & 0x0f]);
        }
        return true;
    }
};

struct DownloadEndpoint {
    const wchar_t* host;
    std::wstring path;
    const char* label;
};

void printDownloadProgress(DWORD received, DWORD total) {
    constexpr int kWidth = 32;
    const int percent = total == 0 ? 0 :
        static_cast<int>((static_cast<unsigned long long>(received) * 100) / total);
    const int filled = (percent * kWidth) / 100;

    std::cout << "\r[";
    for (int i = 0; i < kWidth; ++i)
        std::cout << (i < filled ? '=' : (i == filled && percent < 100 ? '>' : ' '));
    std::cout << "] " << percent << "%  "
              << received << "/" << total << " 字节" << std::flush;
}

bool downloadFromEndpoint(const DownloadEndpoint& endpoint,
                          const std::wstring& destination,
                          const std::string& expectedDigest,
                          std::string& errorMessage) {
    WinHttpHandle session(WinHttpOpen(
        L"A_or_B updater", WINHTTP_ACCESS_TYPE_DEFAULT_PROXY,
        WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0));
    if (session.get() == nullptr) {
        errorMessage = "初始化下载连接失败，系统错误码：" + std::to_string(GetLastError());
        return false;
    }
    if (!WinHttpSetTimeouts(session.get(), 5000, 5000, 10000, 15000)) {
        errorMessage = "设置下载超时失败，系统错误码：" + std::to_string(GetLastError());
        return false;
    }

    WinHttpHandle connection(WinHttpConnect(
        session.get(), endpoint.host, INTERNET_DEFAULT_HTTPS_PORT, 0));
    if (connection.get() == nullptr) {
        errorMessage = "连接下载服务器失败，系统错误码：" + std::to_string(GetLastError());
        return false;
    }

    WinHttpHandle request(WinHttpOpenRequest(
        connection.get(), L"GET", endpoint.path.c_str(), nullptr,
        WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, WINHTTP_FLAG_SECURE));
    if (request.get() == nullptr) {
        errorMessage = "创建下载请求失败，系统错误码：" + std::to_string(GetLastError());
        return false;
    }

    const wchar_t* headers = L"Accept: application/octet-stream\r\n";
    if (!WinHttpSendRequest(request.get(), headers, static_cast<DWORD>(-1L),
                            WINHTTP_NO_REQUEST_DATA, 0, 0, 0) ||
        !WinHttpReceiveResponse(request.get(), nullptr)) {
        errorMessage = "发送下载请求失败，系统错误码：" + std::to_string(GetLastError());
        return false;
    }

    DWORD status = 0;
    DWORD statusSize = sizeof(status);
    if (!WinHttpQueryHeaders(
            request.get(), WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
            WINHTTP_HEADER_NAME_BY_INDEX, &status, &statusSize, WINHTTP_NO_HEADER_INDEX)) {
        errorMessage = "读取下载状态码失败，系统错误码：" + std::to_string(GetLastError());
        return false;
    }
    if (status != 200) {
        errorMessage = "下载服务器返回 HTTP 状态码：" + std::to_string(status);
        return false;
    }

    DWORD total = 0;
    DWORD totalSize = sizeof(total);
    if (!WinHttpQueryHeaders(
            request.get(), WINHTTP_QUERY_CONTENT_LENGTH | WINHTTP_QUERY_FLAG_NUMBER,
            WINHTTP_HEADER_NAME_BY_INDEX, &total, &totalSize, WINHTTP_NO_HEADER_INDEX) ||
        total == 0) {
        errorMessage = "服务器未提供有效的文件大小";
        return false;
    }
    if (total > 100 * 1024 * 1024) {
        errorMessage = "更新包超过 100 MB 的安全上限";
        return false;
    }

    Sha256Hasher hasher;
    if (!hasher.begin(errorMessage)) return false;

    std::ofstream output{std::filesystem::path(destination),
                         std::ios::binary | std::ios::trunc};
    if (!output) {
        errorMessage = "无法创建临时更新文件";
        return false;
    }

    DWORD downloaded = 0;
    int lastPercent = -1;
    printDownloadProgress(0, total);
    while (true) {
        DWORD available = 0;
        if (!WinHttpQueryDataAvailable(request.get(), &available)) {
            errorMessage = "读取下载数据长度失败，系统错误码：" + std::to_string(GetLastError());
            output.close();
            return false;
        }
        if (available == 0) break;

        const DWORD chunkSize = (std::min)(available, static_cast<DWORD>(64 * 1024));
        std::vector<char> buffer(chunkSize);
        DWORD received = 0;
        if (!WinHttpReadData(request.get(), buffer.data(), chunkSize, &received)) {
            errorMessage = "读取下载数据失败，系统错误码：" + std::to_string(GetLastError());
            output.close();
            return false;
        }
        if (received == 0) {
            errorMessage = "下载未完成，文件数据不完整";
            output.close();
            return false;
        }
        if (received > total - downloaded) {
            errorMessage = "实际下载数据超过服务器报告的文件大小";
            output.close();
            return false;
        }
        if (!hasher.update(buffer.data(), received, errorMessage)) {
            output.close();
            return false;
        }

        output.write(buffer.data(), static_cast<std::streamsize>(received));
        if (!output) {
            errorMessage = "写入临时更新文件失败";
            output.close();
            return false;
        }
        downloaded += received;
        const int percent = static_cast<int>(
            (static_cast<unsigned long long>(downloaded) * 100) / total);
        if (percent != lastPercent) {
            printDownloadProgress(downloaded, total);
            lastPercent = percent;
        }
    }
    output.close();
    std::cout << "\n";

    if (!output) {
        errorMessage = "完成临时更新文件写入失败";
        return false;
    }
    if (downloaded != total) {
        errorMessage = "下载未完成，文件数据不完整";
        return false;
    }

    std::string actualDigest;
    if (!hasher.finish(actualDigest, errorMessage)) return false;
    if (actualDigest != expectedDigest) {
        errorMessage = "SHA-256 校验失败，下载文件与发布信息不符";
        return false;
    }
    return true;
}

bool downloadUpdateSetup(const UpdateRelease& release,
                         const std::wstring& destination,
                         std::string& errorMessage) {
    const std::string digestPrefix = "sha256:";
    if (release.updaterDigest.compare(0, digestPrefix.size(), digestPrefix) != 0 ||
        release.updaterDigest.size() != digestPrefix.size() + 64) {
        errorMessage = "发布信息中缺少有效的 SHA-256 校验值";
        return false;
    }
    std::string expectedDigest = release.updaterDigest.substr(digestPrefix.size());
    std::transform(expectedDigest.begin(), expectedDigest.end(), expectedDigest.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    for (unsigned char c : expectedDigest) {
        if (!std::isxdigit(c)) {
            errorMessage = "发布信息中的 SHA-256 校验值格式错误";
            return false;
        }
    }

    const std::string urlPrefix = "https://github.com";
    if (release.updaterUrl.compare(0, urlPrefix.size(), urlPrefix) != 0) {
        errorMessage = "更新链接不是本项目的 GitHub 发布地址";
        return false;
    }
    std::wstring path;
    if (!utf8ToWide(release.updaterUrl.substr(urlPrefix.size()), path)) {
        errorMessage = "更新链接包含无效的 UTF-8 字符";
        return false;
    }

    const DownloadEndpoint endpoints[] = {
        {L"github.com", path, "GitHub"},
        {L"ghfast.top", std::wstring(L"/https://github.com") + path, "ghfast"},
        {L"ghproxy.net", std::wstring(L"/https://github.com") + path, "ghproxy"},
        {L"github.moeyy.xyz", std::wstring(L"/https://github.com") + path, "moeyy"}
    };

    for (const DownloadEndpoint& endpoint : endpoints) {
        std::cout << "正在从 " << endpoint.label << " 下载更新...\n";
        if (downloadFromEndpoint(
                endpoint, destination, expectedDigest, errorMessage)) {
            info("更新", "更新安装包下载并校验成功：版本=%s 来源=%s",
                 release.tag.c_str(), endpoint.label);
            return true;
        }
        warn("更新", "%s 下载失败：%s", endpoint.label, errorMessage.c_str());
        DeleteFileW(destination.c_str());
    }
    return false;
}

bool makeTempFilePath(std::wstring& path, std::string& errorMessage) {
    wchar_t directory[MAX_PATH + 1]{};
    const DWORD directoryCount = static_cast<DWORD>(sizeof(directory) / sizeof(directory[0]));
    const DWORD directoryLength = GetTempPathW(directoryCount, directory);
    if (directoryLength == 0 || directoryLength >= directoryCount) {
        errorMessage = "无法找到 Windows 临时目录";
        return false;
    }

    wchar_t filename[MAX_PATH + 1]{};
    if (GetTempFileNameW(directory, L"AOB", 0, filename) == 0) {
        errorMessage = "无法创建临时更新文件，系统错误码：" +
                       std::to_string(GetLastError());
        return false;
    }
    path = filename;
    return true;
}

bool getInstallDirectory(std::wstring& directory, std::string& errorMessage) {
    std::vector<wchar_t> fullPath(32768);
    const DWORD length = GetModuleFileNameW(
        nullptr, fullPath.data(), static_cast<DWORD>(fullPath.size()));
    if (length == 0 || length >= fullPath.size()) {
        errorMessage = "无法确定当前程序的安装路径";
        return false;
    }
    directory = std::filesystem::path(
        std::wstring(fullPath.data(), length)).parent_path().wstring();
    if (directory.empty()) {
        errorMessage = "当前程序的安装目录为空";
        return false;
    }
    return true;
}

bool requiresElevation(const std::wstring& directory,
                       bool& needsElevation,
                       std::string& errorMessage) {
    const std::wstring probe =
        (std::filesystem::path(directory) /
         (L".aorb_update_probe_" + std::to_wstring(GetCurrentProcessId()) + L"_" +
          std::to_wstring(GetTickCount64()) + L".tmp")).wstring();
    HANDLE file = CreateFileW(
        probe.c_str(), GENERIC_WRITE | DELETE, 0, nullptr, CREATE_NEW,
        FILE_ATTRIBUTE_TEMPORARY | FILE_FLAG_DELETE_ON_CLOSE, nullptr);
    if (file != INVALID_HANDLE_VALUE) {
        CloseHandle(file);
        needsElevation = false;
        return true;
    }

    const DWORD winError = GetLastError();
    if (winError == ERROR_ACCESS_DENIED || winError == ERROR_PRIVILEGE_NOT_HELD) {
        needsElevation = true;
        return true;
    }
    errorMessage = "无法检查安装目录权限，系统错误码：" +
                   std::to_string(winError);
    return false;
}

bool launchDownloadedUpdate(const UpdateRelease& release,
                            const std::wstring& tempPath,
                            std::string& errorMessage) {
    std::wstring installDir;
    if (!getInstallDirectory(installDir, errorMessage)) return false;

    bool needsElevation = false;
    if (!requiresElevation(installDir, needsElevation, errorMessage)) return false;

    const int answer = MessageBoxW(
        nullptr,
        L"更新安装包已下载到临时目录。\n\n点击“确定”后会退出游戏并开始安装。如果安装目录需要管理员权限，Windows 接下来会显示 UAC 确认。取消将保留当前版本。",
        L"A_or_B 更新", MB_OKCANCEL | MB_ICONINFORMATION);
    if (answer != IDOK) {
        DeleteFileW(tempPath.c_str());
        return false;
    }

    std::wstring updaterPath = tempPath;
    const std::size_t extension = updaterPath.find_last_of(L'.');
    if (extension == std::wstring::npos) {
        updaterPath += L".exe";
    } else {
        updaterPath.replace(extension, std::wstring::npos, L".exe");
    }
    if (!MoveFileW(tempPath.c_str(), updaterPath.c_str())) {
        errorMessage = "准备更新安装器失败，系统错误码：" +
                       std::to_string(GetLastError());
        DeleteFileW(tempPath.c_str());
        return false;
    }

    const std::wstring arguments =
        L"/update \"" + installDir + L"\" /waitpid " +
        std::to_wstring(GetCurrentProcessId());
    const HINSTANCE result = ShellExecuteW(
        nullptr, needsElevation ? L"runas" : L"open",
        updaterPath.c_str(), arguments.c_str(), nullptr, SW_HIDE);
    const auto code = reinterpret_cast<std::intptr_t>(result);
    if (code <= 32) {
        errorMessage = "启动更新安装器失败，错误码：" +
                       std::to_string(code);
        DeleteFileW(updaterPath.c_str());
        return false;
    }

    info("更新", "启动静默更新器：版本=%s 需要UAC=%d",
         release.tag.c_str(), needsElevation ? 1 : 0);
    std::cout << "更新器已启动，游戏将退出；安装完成后会提示重新启动。\n";
    return true;
}

enum class StartupAction {
    Quit,
    StartGame,
    Update
};

bool checkForUpdates() {
    std::cout << "\n正在检查更新（GitHub 不可用时会尝试镜像）...\n";
    std::cout.flush();

    UpdateRelease release;
    bool hasRelease = false;
    std::string errorMessage;
    if (!fetchLatestRelease(release, hasRelease, errorMessage)) {
        error("更新", "检查更新失败：%s", errorMessage.c_str());
        std::cout << "检查更新失败：" << errorMessage
                  << "\n请检查网络后重试；若 GitHub 和镜像均不可用，目前无法在线获取版本信息。\n";
        std::cout << "按任意键返回...\n";
        _getch();
        return false;
    }
    if (!hasRelease) {
        info("更新", "GitHub 仓库尚无可用版本");
        std::cout << "仓库暂时没有已发布的版本。\n按任意键返回...\n";
        _getch();
        return false;
    }

    ParsedVersion current;
    ParsedVersion latest;
    if (!parseVersion(ver::kAppVersion, current) ||
        !parseVersion(release.tag, latest)) {
        warn("更新", "无法比较版本号：当前=%s 最新=%s",
             ver::kAppVersion, release.tag.c_str());
        std::cout << "发现发布版本 " << release.tag
                  << "，但版本号格式无法比较。\n";
        std::cout << "无法安全地自动安装该版本。\n按任意键返回...\n";
        _getch();
        return false;
    }

    const int comparison = compareVersions(latest, current);
    if (comparison == 0) {
        info("更新", "已是最新版本：%s", ver::kAppVersion);
        std::cout << "当前已是最新版本：" << ver::kAppVersion << "\n";
        std::cout << "按任意键返回...\n";
        _getch();
        return false;
    }
    if (comparison < 0) {
        info("更新", "本地版本高于公开发布版：当前=%s 发布版=%s",
             ver::kAppVersion, release.tag.c_str());
        std::cout << "本地版本 " << ver::kAppVersion
                  << " 高于仓库最新发布版 " << release.tag
                  << "；当前构建可能尚未发布。\n";
        std::cout << "按任意键返回...\n";
        _getch();
        return false;
    }

    info("更新", "发现新版本：当前=%s 最新=%s 来源=%s",
         ver::kAppVersion, release.tag.c_str(), release.source);
    std::cout << "发现新版本：" << release.tag << "\n"
              << "当前版本：" << ver::kAppVersion << "\n"
              << "是否下载并安装更新？(Y/N)> " << std::flush;
    const int answer = std::toupper(static_cast<unsigned char>(_getch()));
    std::cout << static_cast<char>(answer) << "\n";
    if (answer != 'Y') {
        info("更新", "用户取消更新");
        return false;
    }
    if (release.updaterUrl.empty()) {
        error("更新", "新版本未附带 -updatesetup.exe 更新器");
        std::cout << "该版本未附带静默更新安装器，请维护者使用新版打包流程发布。\n"
                  << "按任意键返回...\n";
        _getch();
        return false;
    }

    std::wstring tempPath;
    if (!makeTempFilePath(tempPath, errorMessage)) {
        error("更新", "%s", errorMessage.c_str());
        std::cout << "无法创建临时下载文件：" << errorMessage << "\n";
        std::cout << "按任意键返回...\n";
        _getch();
        return false;
    }
    if (!downloadUpdateSetup(release, tempPath, errorMessage)) {
        DeleteFileW(tempPath.c_str());
        error("更新", "更新下载失败：%s", errorMessage.c_str());
        std::cout << "更新下载失败：" << errorMessage
                  << "\n已尝试 GitHub 与镜像源，请检查网络后重试。\n"
                  << "按任意键返回...\n";
        _getch();
        return false;
    }
    if (!launchDownloadedUpdate(release, tempPath, errorMessage)) {
        DeleteFileW(tempPath.c_str());
        if (!errorMessage.empty()) {
            error("更新", "启动更新失败：%s", errorMessage.c_str());
            std::cout << "启动更新失败：" << errorMessage << "\n";
        }
        std::cout << "更新未启动，当前版本保持不变。\n按任意键返回...\n";
        _getch();
        return false;
    }
    return true;
}

bool showMoreMenu() {
    while (true) {
        std::cout << "\n更多功能\n"
                  << "  A. 检查更新\n"
                  << "  B. 返回主菜单\n"
                  << "请选择 (A/B)> " << std::flush;
        const int raw = _getch();
        const int key = std::toupper(static_cast<unsigned char>(raw));
        if (key == 'A') {
            std::cout << "A\n";
            if (checkForUpdates()) return true;
        } else if (key == 'B' || raw == kEsc) {
            std::cout << (raw == kEsc ? "ESC\n" : "B\n");
            return false;
        } else {
            std::cout << "\n无效选项，请重新选择。\n";
        }
    }
}

bool confirmStartNewGame() {
    std::cout << "检测到现有存档。开始新游戏会删除该存档。\n"
              << "按 Y 确认开始新游戏，按其他键返回主菜单："
              << std::flush;
    const int key = _getch();
    std::cout << "\n";
    return std::toupper(static_cast<unsigned char>(key)) == 'Y';
}

StartupAction showStartupMenu() {
    while (true) {
        std::cout << "\n主菜单\n"
                  << "  A. 开始新游戏\n"
                  << "  B. 读取存档开始游戏\n"
                  << "  C. 更多\n"
                  <<RGB(128,128,128)
                  << "  D. 设置（预留）\n"
                  <<resetColor()
                  << "  ESC. 退出\n"
                  << "请选择> " << std::flush;

        const int raw = _getch();
        const int key = std::toupper(static_cast<unsigned char>(raw));
        info("host", "主菜单按键='%c' 键码=%d",
             raw >= 32 && raw <= 126 ? raw : '?', raw);

        if (raw == kEsc) return StartupAction::Quit;
        if (key == 'C') {
            std::cout << "C\n";
            if (showMoreMenu()) return StartupAction::Update;
            continue;
        }
        if (key == 'D') {
            std::cout << "D\n设置功能目前预留，尚未开放。\n";
            std::cout << "按任意键返回主菜单...\n";
            _getch();
            continue;
        }
        if (key != 'A' && key != 'B') {
            std::cout << "\n无效选项，请重新选择。\n";
            continue;
        }

        AorbSaveData save{};
        const int saveResult = aorb_save_read(&save);
        if (saveResult != AORB_OK) {
            error("host", "启动菜单读取存档失败：%d %s",
                  saveResult, aorb_last_error());
            std::cout << "\n读取存档失败：" << aorb_last_error()
                      << "\n请检查存档目录后重试。\n按任意键返回...\n";
            _getch();
            continue;
        }

        if (key == 'B') {
            std::cout << "B\n";
            if (!save.valid) {
                info("host", "选择读取存档，但当前没有有效存档");
                std::cout << "没有找到有效存档。\n按任意键返回主菜单...\n";
                _getch();
                continue;
            }
            if (aorb_continue_game() == nullptr) {
                error("host", "继续存档失败：%s", aorb_last_error());
                std::cout << "读取存档失败：" << aorb_last_error()
                          << "\n存档保留未删除。\n按任意键返回主菜单...\n";
                _getch();
                continue;
            }
            info("host", "从存档继续：关卡=%s", save.level);
            clearScreen();
            return StartupAction::StartGame;
        }

        std::cout << "A\n";
        if (save.valid) {
            std::cout << "存档进度：" << (save.title[0] ? save.title : save.level)
                      << "（" << save.level << "）\n";
            if (!confirmStartNewGame()) {
                info("host", "取消开始新游戏，保留现有存档");
                continue;
            }
            const int clearResult = aorb_save_clear();
            if (clearResult != AORB_OK) {
                error("host", "清除旧存档失败：%d %s",
                      clearResult, aorb_last_error());
                std::cout << "清除旧存档失败：" << aorb_last_error()
                          << "\n旧存档已保留，请检查权限后重试。\n按任意键返回...\n";
                _getch();
                continue;
            }
        }
        if (aorb_new_game() == nullptr) {
            error("host", "开始新游戏失败：%s", aorb_last_error());
            std::cout << "开始新游戏失败：" << aorb_last_error()
                      << "\n按任意键返回...\n";
            _getch();
            continue;
        }
        info("host", "开始新游戏");
        clearScreen();
        return StartupAction::StartGame;
    }
}

}  // namespace

// 存档位置：
//   1. 环境变量 AORB_SAVE 指定的路径（最高优先级）
//   2. 当前目录可写 -> data\save.sav（便携模式，直接跑在项目目录里）
//   3. 否则 %LOCALAPPDATA%\A_or_B\save.sav
//      —— 装到 Program Files 时程序目录是只读的，必须换到用户目录，
//         否则存档写不进去。
std::string resolveSavePath() {
    if (const char* env = std::getenv("AORB_SAVE")) {
        if (env[0] != '\0') return env;
    }

    std::error_code ec;
    std::filesystem::create_directories("data", ec);
    if (!ec) {
        const std::string probe = "data\\.aorb_write_probe";
        std::ofstream t(probe, std::ios::out | std::ios::trunc);
        if (t) {
            t.close();
            std::filesystem::remove(probe, ec);
            return "data/save.sav";
        }
    }

    if (const char* local = std::getenv("LOCALAPPDATA")) {
        if (local[0] != '\0') {
            const std::string dir = std::string(local) + "\\A_or_B";
            std::filesystem::create_directories(dir, ec);
            return dir + "\\save.sav";
        }
    }
    return "data/save.sav";   // 兜底
}

int main(int argc, char** argv) {
    // 日志先于一切初始化：即使后面 DLL 初始化失败，也要留下记录。
    // 横幅写明版本与 core API，方便事后辨认这份日志属于哪个构建。
    const int api = aorb_api_version();
    init("logs", std::string(ver::kAppVersion) + " | Core API " + std::to_string(api));
    set_level(LevelInfo);
    info("host", "A_or_B %s 正在启动", ver::kAppVersion);

    if (GetConsoleWindow() != nullptr && !SetConsoleOutputCP(CP_UTF8)) {
        error("host", "设置控制台输出编码为 UTF-8 失败");
        MessageBoxW(nullptr, L"设置控制台输出编码为UTF-8失败，请检查系统设置或权限。",
                    L"A_or_B程序错误", MB_OK | MB_ICONERROR);
        shutdown();
        return 1;
    }

    showLicensePrompt();
    resetColor();
    std::cout << "\033[2J\033[1;1H";

    color(135, 206, 235);
    std::cout << "A_or_B" << std::endl;
    resetColor();
    std::cout << "开发者: WZT\n"
              << "邮箱: 2484896217@qq.com\n"
              << "当前程序版本: " << ver::kAppVersion << "\n"
              << "此版本更新时间:" << ver::kAppBuild << "\n"
              << "上次构建时间:" << __DATE__ << " " << __TIME__ << "\n"
              << SeparatorLine << "\n"
              << "本程序为A_or_B程序的测试版本，可能存在一些问题，请谨慎使用\n"
              << "如果在使用过程中遇到问题，请联系开发者反馈\n"
              << SeparatorLine << "\n";

    // DLL 内部的事件从这里汇入同一个日志文件
    aorb_log_set_sink(sink_for_dll, nullptr);

    // 比对 API 版本：不匹配就停，别拿不兼容的 DLL 继续跑
    if (api != AORB_API_VERSION) {
        std::cout << "核心库版本不匹配：DLL 为 " << api
                  << "，本程序需要 " << AORB_API_VERSION << "\n";
        error("host", "核心 API 版本不匹配：DLL=%d 程序=%d",
                api, AORB_API_VERSION);
        shutdown();
        return 1;
    }

    // 允许命令行覆盖自动备份间隔，方便测试
    {
        const std::string k = "--backup-interval=";
        for (int i = 1; i < argc; ++i) {
            const std::string a = argv[i];
            if (a.rfind(k, 0) == 0) {
                const int sec = std::atoi(a.c_str() + k.size());
                aorb_backup_set_interval(sec);
                info("host", "命令行设置自动备份间隔=%d秒", sec);
            }
        }
    }

    const std::string savePath = resolveSavePath();
    info("host", "存档路径=%s", savePath.c_str());

    if (aorb_init(savePath.c_str()) != AORB_OK) {
        std::cout << "核心库初始化失败：" << aorb_last_error() << "\n";
        error("host", "核心库初始化失败：%s", aorb_last_error());
        shutdown();
        return 1;
    }

    // ---- 启动菜单 ----
    const StartupAction startupAction = showStartupMenu();
    if (startupAction != StartupAction::StartGame) {
        info("host", startupAction == StartupAction::Update
                         ? "玩家确认退出以安装更新"
                         : "玩家从启动菜单退出");
        aorb_shutdown();
        shutdown();
        return 0;
    }

    // ---- 主循环 ----
    while (true) {
        clearScreen();
        showScene();

        const int n = showChoices();

        if (n == 0) {                              // 结局
            info("host", "到达结局：场景=%s", aorb_current_scene());
            aorb_save_clear();
            std::cout << "\n（结束，按任意键退出）\n";
            const int key = _getch();
            info("host", "结局画面按键='%c' 键码=%d，执行退出",
                           key >= 32 && key <= 126 ? key : '?', key);
            break;
        }

        aorb_save_write(0);                        // 进场景就自动备份（按间隔节流）

        const int pick = waitChoice(n);
        if (pick < 0) {                            // ESC
            if (askQuit()) {
                info("host", "玩家确认退出：场景=%s", aorb_current_scene());
                break;
            }
            info("host", "取消退出，返回主循环：场景=%s",
                           aorb_current_scene());
            continue;
        }

        const char* previousScene = aorb_current_scene();
        if (aorb_choose(pick) == nullptr) {
            error("host", "推进场景失败：%s", aorb_last_error());
            std::cout << "推进失败：" << aorb_last_error() << "\n";
            break;
        }
        info("host", "场景跳转：%s -> %s",
                   previousScene, aorb_current_scene());

        Sleep(800);                                // 跳转前留一点余韵
    }

    info("host", "宿主程序正在退出");
    aorb_shutdown();
    shutdown();
    return 0;
}
