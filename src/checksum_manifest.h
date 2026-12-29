#pragma once
static bool checksumTask(const std::string &title, const std::string &label, bool *cancelled,
                         const std::function<bool(const zfm::console::ProgressCallback &)> &task) {
    if (!cancelled)
        return task([](auto, auto) { return false; });
    *cancelled = false;
    if (!showProgress(title, label, 0, 1, themePanel(), true)) {
        *cancelled = true;
        return false;
    }
    try {
        return zfm::console::withActivity(task, *cancelled);
    } catch (const ChecksumCancelled &) {
        *cancelled = true;
        return false;
    }
}
static bool createChecksums(const std::vector<fs::path> &roots, const fs::path &output,
                            const std::string &algorithm, bool recursive, bool separate, bool unixFormat,
                            bool perDirectory = false, bool *cancelled = nullptr) {
    const auto alg = normalizedAlgorithm(algorithm);
    if (alg.empty())
        return false;
    const auto ext = checksumExt(alg);
    const auto title = russian() ? "Создание контрольных сумм" : "Creating checksums";
    std::map<fs::path, std::vector<fs::path>> groups;
    std::set<fs::path> files;
    uint64_t total = 0;
    auto scan = [&](const auto &stop) {
        auto add = [&](const fs::path &p) {
            if (stop(0, 0))
                throw ChecksumCancelled{};
            if (!fs::is_symlink(p) && fs::is_regular_file(p))
                files.insert(fs::absolute(p).lexically_normal());
        };
        for (auto &root : roots) {
            if (fs::is_symlink(root))
                continue;
            if (fs::is_regular_file(root))
                add(root);
            else if (!fs::is_directory(root))
                return false;
            else if (recursive) {
                for (auto &it : fs::recursive_directory_iterator(root))
                    add(it.path());
            } else
                for (auto &it : fs::directory_iterator(root))
                    add(it.path());
        }
        for (const auto &file : files) {
            if (stop(0, 0))
                return false;
            auto target = output;
            if (separate) {
                auto base = file;
                base.replace_extension();
                if (normalizedAlgorithm(file.extension().u8string().substr(file.has_extension() ? 1 : 0)) ==
                        alg &&
                    files.count(base))
                    continue;
                target = file;
                target += ext;
            } else if (perDirectory)
                target = file.parent_path() / ("Checksums" + ext);
            if (target.empty() || fs::is_symlink(target))
                return false;
            std::error_code ec;
            if (file == target || fs::equivalent(file, target, ec))
                continue;
            groups[target].push_back(file);
            total += fs::file_size(file);
        }
        return !groups.empty();
    };
    if (!checksumTask(title, russian() ? "Сбор файлов" : "Scanning files", cancelled, scan))
        return false;
    if (cancelled) {
        size_t existing = 0;
        for (auto &group : groups)
            if (fs::exists(group.first)) {
                if (!fs::is_regular_file(group.first))
                    return false;
                ++existing;
            }
        if (existing && !zfm::console::confirm(
                            russian() ? "Контрольные суммы" : "Checksums",
                            (russian() ? "Заменить существующие файлы: " : "Replace existing files: ") +
                                std::to_string(existing) + "?",
                            russian() ? "Да" : "Yes", russian() ? "Нет" : "No")) {
            *cancelled = true;
            return false;
        }
    }
    const auto label =
        alg + "  " +
        (groups.size() == 1 ? pathText(groups.begin()->first.filename())
                            : std::to_string(groups.size()) + (russian() ? " списков" : " lists"));
    return checksumTask(title, label, cancelled, [&](const auto &stop) {
        uint64_t done = 0;
        auto tick = [&](uint64_t n) {
            done += n;
            return stop(done, total);
        };
        for (auto &[target, paths] : groups) {
            if (tick(0))
                return false;
            auto base = fs::absolute(target).parent_path().lexically_normal();
            const auto extension = target.extension().u8string();
            const auto format = normalizedAlgorithm(extension.empty() ? "" : extension.substr(1));
            if (!format.empty() && format != alg)
                return false;
            zfm::StagingDirectory stage(target);
            auto temp = stage.path() / "manifest";
            std::ofstream out(temp, std::ios::binary);
            if (!out)
                return false;
            for (auto &file : paths) {
                if (tick(0))
                    return false;
                const auto rel = file.lexically_relative(base);
                if (rel.empty())
                    return false;
                auto name = unixFormat ? rel.generic_u8string() : pathText(rel);
                if (name.find_first_of("\r\n") != name.npos)
                    return false;
#ifndef _WIN32
                if (name.find('\\') != name.npos)
                    return false;
#endif
                auto sum = checksumFile(file, alg, tick);
                if (alg == "CRC32") {
                    if (name.front() == '#' || name.front() == ';' || name.front() == ' ' ||
                        name.front() == '\t')
                        name = "./" + name;
                    for (auto &c : sum)
                        c = char(std::toupper((unsigned char)c));
                    out << name << " " << sum;
                } else if (format.empty() && (alg == "BLAKE3" || alg.rfind("SHA3_", 0) == 0)) {
                    auto tag = alg;
                    std::replace(tag.begin(), tag.end(), '_', '-');
                    out << tag << " (" << name << ") = " << sum;
                } else
                    out << sum << " *" << name;
                if (!(out << (unixFormat ? "\n" : "\r\n")))
                    return false;
            }
            out.close();
            if (!out || tick(0))
                return false;
            fs::rename(temp, target);
        }
        return true;
    });
}

struct CheckRow {
    std::string name, sum, alg;
    fs::path file;
};
static bool parseChecksum(std::string line, const std::string &format, CheckRow &row) {
    auto first = line.find_first_not_of(" \t");
    if (first == line.npos)
        return false;
    line.erase(0, first);
    auto digest = [](const std::string &s) {
        return !s.empty() && s.find_first_not_of("0123456789abcdefABCDEF") == s.npos;
    };
    auto open = line.find(" ("), close = line.rfind(") =");
    row.alg = format;
    if (open != line.npos && close != line.npos && close > open + 2 &&
        !normalizedAlgorithm(line.substr(0, open)).empty()) {
        row.alg = normalizedAlgorithm(line.substr(0, open));
        if (!format.empty() && row.alg != format)
            return false;
        row.name = line.substr(open + 2, close - open - 2);
        auto pos = line.find_first_not_of(" \t", close + 3);
        if (pos == line.npos)
            return false;
        row.sum = line.substr(pos);
    } else {
        const auto sep = line.find_first_of(" \t");
        if (sep == line.npos)
            return false;
        auto end = line.find_last_not_of(" \t");
        if (end <= sep)
            return false;
        const auto last = line.find_last_of(" \t", end);
        auto tail = line.substr(last + 1, end - last);
        const bool legacy = sep == 8 && digest(line.substr(0, sep)) && line.compare(sep, 3, "  *") == 0;
        if (!legacy &&
            (format == "CRC32" || (format.empty() && !(sep >= 32 && digest(line.substr(0, sep))))) &&
            tail.size() == 8 && digest(tail)) {
            row.name = line.substr(0, last);
            row.sum = tail;
            row.alg = "CRC32";
        } else {
            row.sum = line.substr(0, sep);
            auto pos = line.find_first_not_of(" \t", sep);
            if (pos == line.npos)
                return false;
            if (line[pos] == '*')
                ++pos;
            else if (line.compare(sep, 2, "  ") == 0)
                pos = sep + 2;
            row.name = line.substr(pos);
            if (row.alg.empty()) {
                // A plain .sha file identifies SHA1 by its 40 hexadecimal digits.
                if (row.sum.size() == 40)
                    row.alg = "SHA1";
                else
                    for (auto &a : checksumAlgorithms)
                        if (digestLength(a) == row.sum.size()) {
                            row.alg = a;
                            break;
                        }
            }
        }
    }
    auto end = row.sum.find_last_not_of(" \t");
    if (end != row.sum.npos)
        row.sum.resize(end + 1);
    if (row.name.empty() || row.name.find('\0') != row.name.npos || row.alg.empty() || !digest(row.sum) ||
        row.sum.size() != digestLength(row.alg))
        return false;
    for (auto &c : row.sum)
        c = char(std::tolower((unsigned char)c));
    std::replace(row.name.begin(), row.name.end(), '\\', '/');
    if (row.name.front() == '/' || (row.name.size() > 1 && row.name[1] == ':'))
        return false;
    return true;
}

// An explicit list may be large. A wildcard must not scan arbitrary binary files.
static constexpr uint64_t maskLimit = 2 * 1024 * 1024;
static void checkManifest(const fs::path &manifest, bool masked, size_t listCount, const zfm::console::CheckSink &emit) {
    using S = zfm::console::CheckState;
    const auto name = pathText(manifest.filename());
    if (!emit({S::List, name, {}, {}, {}, 0, listCount}))
        throw ChecksumCancelled{};
    if (!fs::is_regular_file(manifest)) {
        emit({fs::exists(manifest) ? S::Error : S::Missing, name});
        return;
    }
    const auto stamp = fs::last_write_time(manifest);
    const auto length = fs::file_size(manifest);
    if (masked && length > maskLimit) {
        emit({S::Invalid, name, "2 MiB"});
        return;
    }
    std::ifstream in(manifest, std::ios::binary);
    if (!in) {
        emit({S::Error, name});
        return;
    }
    auto ext = manifest.extension().u8string();
    auto format = normalizedAlgorithm(ext.empty() ? "" : ext.substr(1));
    std::vector<char> buf(128 * 1024);
    std::string line;
    size_t number = 0, valid = 0, invalid = 0;
    std::vector<size_t> firstErrors;
    auto issue = [&](size_t n) {
        if (!emit({S::Error, name + " #" + std::to_string(n)}))
            throw ChecksumCancelled{};
    };
    auto malformed = [&] {
        ++invalid;
        if (valid)
            issue(number);
        else if (firstErrors.size() < 128)
            firstErrors.push_back(number);
    };
    while (in.getline(buf.data(), buf.size())) {
        ++number;
        if (!emit({S::Progress, {}}))
            throw ChecksumCancelled{};
        line.assign(buf.data(), size_t(in.gcount()) - (in.eof() ? 0 : 1));
        if (!line.empty() && line.back() == '\r')
            line.pop_back();
        if (number == 1 && line.compare(0, 3, "\xef\xbb\xbf") == 0)
            line.erase(0, 3);
        auto p = line.find_first_not_of(" \t");
        if (p == line.npos || line[p] == '#' || line[p] == ';')
            continue;
        CheckRow row{};
        if (!parseChecksum(line, format, row)) {
            malformed();
            continue;
        }
        if (!valid++) {
            for (auto n : firstErrors)
                issue(n);
            if (invalid > firstErrors.size())
                issue(number - 1);
        }
        try {
            const auto path = manifest.parent_path() / fs::u8path(row.name);
            if (!fs::exists(path)) {
                emit({S::Missing, row.name, row.alg});
                continue;
            }
            if (!fs::is_regular_file(path)) {
                emit({S::Error, row.name, row.alg});
                continue;
            }
            auto size = fs::file_size(path);
            if (!emit({S::Reading, row.name, row.alg, {}, {}, 0, size}))
                throw ChecksumCancelled{};
            uint64_t done = 0;
            auto got = checksumFile(path, row.alg, [&](uint64_t n) {
                done += n;
                return !emit({S::Progress, {}, {}, {}, {}, done, size});
            });
            if (!emit({got == row.sum ? S::Match : S::Mismatch, row.name, row.alg, row.sum, got, done, size}))
                throw ChecksumCancelled{};
        } catch (const std::exception &) {
            emit({S::Error, row.name, row.alg});
        }
    }
    if (in.bad() || fs::last_write_time(manifest) != stamp || fs::file_size(manifest) != length)
        emit({S::Error, name});
    else if (!valid)
        emit({S::Invalid, name});
    else if (!in.eof())
        issue(number + 1);
}
static void checkRequest(const std::vector<fs::path> &requests, const zfm::console::CheckSink &emit) {
    using S = zfm::console::CheckState;
    std::set<fs::path> seen;
    auto check = [&](const fs::path &file, bool masked, size_t count) {
        if (!seen.insert(fs::absolute(file).lexically_normal()).second)
            return;
        try {
            checkManifest(file, masked, count, emit);
        } catch (const std::exception &) {
            emit({S::Error, pathText(file)});
        }
    };
    try {
        for (auto &request : requests) {
            auto mask = pathText(request.filename());
            if (mask.find_first_of("*?") == mask.npos) {
                check(request, false, requests.size());
                continue;
            }
            auto parent = request.parent_path();
            if (parent.empty())
                parent = fs::current_path();
            const zfm::FileMask filter(mask);
            std::vector<fs::path> paths;
            for (auto &item : fs::directory_iterator(parent)) {
                if (!emit({S::Progress, {}}))
                    return;
                if (filter.includes(pathText(item.path().filename())) && !item.is_symlink() &&
                    item.is_regular_file())
                    paths.push_back(item.path());
            }
            std::sort(paths.begin(), paths.end());
            if (paths.empty())
                emit({S::Missing, mask});
            for (auto &p : paths)
                check(p, true, paths.size());
        }
    } catch (const ChecksumCancelled &) {
    }
}
static std::string verifyChecksums(const fs::path &manifest, bool *passed = nullptr) {
    using S = zfm::console::CheckState;
    size_t ok = 0, bad = 0, missing = 0, errors = 0;
    std::string problems, good;
    checkRequest({manifest}, [&](const zfm::console::CheckEvent &e) {
        switch (e.state) {
        case S::Match:
            ++ok;
            good += "OK      " + e.name + "\n";
            break;
        case S::Mismatch:
            ++bad;
            problems +=
                "BAD     " + e.name + "\n  Expected " + e.expected + "\n  Actual   " + e.actual + "\n";
            break;
        case S::Missing:
            ++missing;
            problems += "MISSING " + e.name + "\n";
            break;
        case S::Invalid:
            ++errors;
            problems += "ERROR   not a checksum file: " + e.name + "\n";
            break;
        case S::Error:
            ++errors;
            problems += "ERROR   " + e.name + "\n";
            break;
        default:
            break;
        }
        return true;
    });
    if (passed)
        *passed = ok && !bad && !missing && !errors;
    return "OK=" + std::to_string(ok) + " BAD=" + std::to_string(bad) +
           " MISSING=" + std::to_string(missing) + " ERROR=" + std::to_string(errors) + "\n\n" + problems +
           good;
}
