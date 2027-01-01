#pragma once

#include <cerrno>
#include <cstdio>
#include <system_error>
#include <thread>
#ifdef _WIN32
#include <fcntl.h>
#include <io.h>
#else
#include <unistd.h>
#endif

namespace text_bindings
{
// File::import can silently drop a DataBind except for a C stderr warning.
// Observe one synchronous import at a time (stderr is process-wide). Drain
// the pipe concurrently so long diagnostics cannot block the importer.
// Forward them without a temporary file, including during --check.
class ImportWarnings
{
public:
    explicit ImportWarnings(bool enabled)
    {
        if (!enabled || std::fflush(stderr) != 0)
        {
            return;
        }
        m_saved = dup(errorFd());
        if (m_saved < 0)
        {
            return;
        }

        int channel[2];
        if (pipe(channel) != 0)
        {
            close(m_saved);
            m_saved = -1;
            return;
        }
        const bool redirected = redirect(channel[1]);
        close(channel[1]);
        if (redirected)
        {
            try
            {
                m_reader =
                    std::thread(&ImportWarnings::forward, this, channel[0]);
                return;
            }
            catch (const std::system_error&)
            {
                // Capture unavailable. Restore stderr and mark incomplete.
            }
        }
        close(channel[0]);
        finish();
    }

    ImportWarnings(const ImportWarnings&) = delete;
    ImportWarnings& operator=(const ImportWarnings&) = delete;
    ~ImportWarnings() { finish(); }

    bool finish()
    {
        if (m_saved < 0)
        {
            return true;
        }
        const bool flushed = std::fflush(stderr) == 0;
        const bool restored = redirect(m_saved);
        if (!restored)
        {
            close(errorFd()); // The reader still needs EOF.
        }
        const bool captured = m_reader.joinable();
        if (captured)
        {
            m_reader.join();
        }
        close(m_saved);
        m_saved = -1;
        return !flushed || !restored || !captured || m_warning;
    }

private:
    std::thread m_reader;
    int m_saved = -1;
    bool m_warning = false;

#ifdef _WIN32
    // Keep the pipe binary so that only the original stderr translates LF.
    static int errorFd() { return _fileno(stderr); }
    static int dup(int fd) { return fd < 0 ? -1 : _dup(fd); }
    static int dup2(int fd, int dest) { return _dup2(fd, dest); }
    static int close(int fd) { return _close(fd); }
    static int pipe(int* fds)
    {
        return _pipe(fds, 4096, _O_BINARY | _O_NOINHERIT);
    }
    static int read(int fd, char* buffer, unsigned size)
    {
        return _read(fd, buffer, size);
    }
    static int write(int fd, const char* buffer, unsigned size)
    {
        return _write(fd, buffer, size);
    }
#else
    static int errorFd() { return STDERR_FILENO; }
#endif

    static bool redirect(int fd)
    {
        while (dup2(fd, errorFd()) < 0)
        {
            if (errno != EINTR)
            {
                return false;
            }
        }
        return true;
    }

    void forward(int input)
    {
        char buffer[4096];
        for (;;)
        {
            const auto size = read(input, buffer, sizeof(buffer));
            if (size < 0 && errno == EINTR)
            {
                continue;
            }
            if (size <= 0)
            {
                m_warning |= size < 0;
                break;
            }
            m_warning = true;
            for (int offset = 0; offset < size;)
            {
                const auto sent =
                    write(m_saved, buffer + offset, size - offset);
                if (sent < 0 && errno == EINTR)
                {
                    continue;
                }
                if (sent <= 0)
                {
                    break;
                }
                offset += sent;
            }
        }
        close(input);
    }
};
} // namespace text_bindings
