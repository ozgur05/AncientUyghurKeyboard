#include "Logger.h"
#include "win/WinPaths.h"

#include <windows.h>
#include <filesystem>

namespace fs = std::filesystem;

namespace {
constexpr uintmax_t kMaxLogBytes = 2u * 1024u * 1024u; // 2 MB rotation cap
constexpr size_t    kMaxEarlyEntries = 128;
} // namespace

Logger& Logger::Instance()
{
    static Logger instance;
    return instance;
}

std::wstring Logger::FormatLine(LogLevel level, const std::wstring& msg)
{
    SYSTEMTIME st;
    GetLocalTime(&st);

    wchar_t ts[32];
    swprintf_s(ts, L"%04d-%02d-%02d %02d:%02d:%02d",
               st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute, st.wSecond);

    return std::wstring(ts) + L" [" + LevelName(level) + L"] " + msg + L"\n";
}

void Logger::Init(const std::wstring& path, LogLevel level)
{
    std::lock_guard<std::mutex> lk(m_mutex);
    m_level = level;
    m_initialized = true;
    if (m_file.is_open())
        m_file.close();

    // Rotate app.log -> app.log.old if it grew beyond kMaxLogBytes.
    std::error_code ec;
    fs::path p(path);
    if (fs::exists(p, ec)) {
        auto sz = fs::file_size(p, ec);
        if (!ec && sz > kMaxLogBytes) {
            fs::path oldPath(path + L".old");
            fs::remove(oldPath, ec);
            ec.clear();
            fs::rename(p, oldPath, ec);
        }
    }

    m_file.open(p, std::ios::app | std::ios::binary);
    if (m_file.is_open() && m_level != LogLevel::Off) {
        for (const auto& e : m_earlyBuffer) {
            if (e.level >= m_level) {
                const std::string utf8 = win::WideToUtf8(e.formatted);
                m_file.write(utf8.data(), static_cast<std::streamsize>(utf8.size()));
            }
        }
        m_file.flush();
    }
    m_earlyBuffer.clear();
}

void Logger::SetLevel(LogLevel level)
{
    std::lock_guard<std::mutex> lk(m_mutex);
    m_level = level;
}

const wchar_t* Logger::LevelName(LogLevel level)
{
    switch (level) {
        case LogLevel::Trace: return L"TRACE";
        case LogLevel::Info:  return L"INFO ";
        case LogLevel::Warn:  return L"WARN ";
        case LogLevel::Error: return L"ERROR";
        default:              return L"?????";
    }
}

void Logger::Log(LogLevel level, const std::wstring& msg)
{
    std::lock_guard<std::mutex> lk(m_mutex);
    if (!m_initialized) {
        if (m_earlyBuffer.size() < kMaxEarlyEntries)
            m_earlyBuffer.push_back({ level, FormatLine(level, msg) });
        return;
    }

    if (m_level == LogLevel::Off || level < m_level)
        return;
    if (!m_file.is_open())
        return;

    const std::string utf8 = win::WideToUtf8(FormatLine(level, msg));
    m_file.write(utf8.data(), static_cast<std::streamsize>(utf8.size()));
    if (level >= LogLevel::Info)
        m_file.flush(); // avoid per-keystroke synchronous disk flush on Trace
}
