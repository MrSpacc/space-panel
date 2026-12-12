// SPDX-License-Identifier: GPL-2.0-or-later

// Optional privileged adapter. Accept only numeric IP addresses and bounded
// absolute expirations. Never accept nft syntax, filenames or table names.
#include <arpa/inet.h>
#include <sys/mman.h>
#include <unistd.h>

#include <charconv>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <string_view>

int main(const int argc, char **argv)
{
    const bool preview = (argc == 2) && (std::string_view(argv[1]) == "--preview");
    if ((argc != 1) && !preview)
        return 2;

    alarm(5);
    const int fd = memfd_create("qbt-guard", MFD_CLOEXEC);
    if (fd < 0)
        return 1;

    FILE *out = preview ? stdout : fdopen(fd, "w");
    if (!out)
        return 1;

    std::fputs("flush set inet qbt_guard banned4\nflush set inet qbt_guard banned6\n", out);
    const auto now = std::time(nullptr);
    char line[96] {};
    int count = 0;
    while (std::fgets(line, sizeof(line), stdin))
    {
        char *space = std::strchr(line, ' ');
        char *end = std::strchr(line, '\n');
        if (!space || !end || (++count > 1024))
            return 2;

        *space = '\0';
        std::time_t until = 0;
        const auto parsed = std::from_chars(space + 1, end, until);
        if ((parsed.ec != std::errc()) || (parsed.ptr != end) || (until > (now + 900)))
            return 2;

        const bool v6 = std::strchr(line, ':') != nullptr;
        const int family = v6 ? AF_INET6 : AF_INET;
        in6_addr raw {};
        char ip[INET6_ADDRSTRLEN] {};
        if ((inet_pton(family, line, &raw) != 1) || !inet_ntop(family, &raw, ip, sizeof(ip)))
            return 2;
        if (v6 ? (IN6_IS_ADDR_LOOPBACK(&raw) || IN6_IS_ADDR_V4MAPPED(&raw) || IN6_IS_ADDR_UNSPECIFIED(&raw))
               : ((raw.s6_addr[0] == 127) || (raw.s6_addr[0] == 0)))
            return 2;

        if (until > now)
        {
            std::fprintf(out, "add element inet qbt_guard banned%d { %s timeout %ds }\n",
                v6 ? 6 : 4, ip, static_cast<int>(until - now));
        }
    }

    if (std::ferror(stdin) || std::ferror(out) || (std::fflush(out) != 0))
        return 1;
    if (preview)
        return 0;
    if ((lseek(fd, 0, SEEK_SET) < 0) || (dup2(fd, STDIN_FILENO) < 0))
        return 1;

    char *const env[] = {nullptr};
    execle("/usr/bin/nft", "nft", "-f", "-", nullptr, env);
    execle("/usr/sbin/nft", "nft", "-f", "-", nullptr, env);
    return 1;
}
