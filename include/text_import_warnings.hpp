#pragma once

#include <cerrno>
#include <cstdio>
#include <system_error>
#include <thread>
#include <unistd.h>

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
        m_saved = dup(STDERR_FILENO);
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
            close(STDERR_FILENO); // The reader still needs EOF.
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

    static bool redirect(int fd)
    {
        while (dup2(fd, STDERR_FILENO) < 0)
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
            for (ssize_t offset = 0; offset < size;)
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
