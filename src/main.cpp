#include <algorithm>
#include <array>
#include <cerrno>
#include <cmath>
#include <csignal>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <map>
#include <nlohmann/json.hpp>
#include <optional>
#include <regex>
#include <sstream>
#include <stdexcept>
#include <string>
#include <sys/wait.h>
#include <unistd.h>
#include <vector>
namespace fs = std::filesystem;
using J = nlohmann::json;
using S = std::string;
using V = std::vector<S>;
struct Error : std::runtime_error {
    using runtime_error::runtime_error;
};
constexpr auto version = "0.3.0";
volatile std::sig_atomic_t interrupted = 0;
void interrupt(int) { interrupted = 1; }
void say(const S& s) { std::cerr << s << '\n'; }
S lower(S s) {
    for (auto& c : s)
        c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}
S trim(S s) {
    auto a = s.find_first_not_of(" \t\r\n");
    if (a == S::npos)
        return "";
    return s.substr(a, s.find_last_not_of(" \t\r\n") - a + 1);
}
S env(const char* k, S fallback = "") {
    const char* v = std::getenv(k);
    return v ? v : fallback;
}
fs::path expand(S s) {
    if (s == "~" || s.starts_with("~/"))
        s = env("HOME") + s.substr(1);
    return fs::absolute(s).lexically_normal();
}
bool has(const S& name) {
    if (name.find('/') != S::npos)
        return access(name.c_str(), X_OK) == 0;
    std::stringstream ss(env("PATH"));
    S p;
    while (std::getline(ss, p, ':'))
        if (access((fs::path(p.empty() ? "." : p) / name).c_str(), X_OK) == 0)
            return true;
    return false;
}
S engine() { return env("DVDMAX_ENGINE", "metalfx-upscale"); }
S run(V args, bool capture = false) {
    if (interrupted)
        throw Error("Cancelled");
    int fd[2];
    if (capture && pipe(fd))
        throw Error("pipe failed");
    std::vector<char*> av;
    for (auto& x : args)
        av.push_back(x.data());
    av.push_back(nullptr);
    pid_t pid = fork();
    if (pid < 0) {
        if (capture) {
            close(fd[0]);
            close(fd[1]);
        }
        throw Error("fork failed");
    }
    if (!pid) {
        signal(SIGINT, SIG_DFL);
        signal(SIGTERM, SIG_DFL);
        if (capture) {
            close(fd[0]);
            dup2(fd[1], STDOUT_FILENO);
            close(fd[1]);
        }
        execvp(av[0], av.data());
        _exit(127);
    }
    S output;
    if (capture) {
        close(fd[1]);
        char b[8192];
        for (;;) {
            ssize_t n = read(fd[0], b, sizeof(b));
            if (n > 0)
                output.append(b, n);
            else if (n < 0 && errno == EINTR) {
                if (interrupted)
                    kill(pid, SIGTERM);
                continue;
            } else
                break;
        }
        close(fd[0]);
    }
    int status = 0;
    while (waitpid(pid, &status, 0) < 0) {
        if (errno != EINTR)
            throw Error("waitpid failed");
        if (interrupted)
            kill(pid, SIGTERM);
    }
    if (interrupted)
        throw Error("Cancelled");
    if (!WIFEXITED(status) || WEXITSTATUS(status) != 0)
        throw Error(args[0] + " failed" +
                    (WIFEXITED(status) ? ": " + std::to_string(WEXITSTATUS(status)) : " (signal)"));
    return output;
}
void add(V& a, const V& b) { a.insert(a.end(), b.begin(), b.end()); }
void ff(V args) {
    V a = {"ffmpeg", "-hide_banner", "-nostdin", "-y"};
    add(a, args);
    run(a);
}
J probe(V args) {
    V a = {"ffprobe",        "-v",  "error", "-show_streams", "-show_format",
           "-show_chapters", "-of", "json"};
    add(a, args);
    return J::parse(run(a, true));
}
J probe(const fs::path& p) { return probe(V{p.string()}); }
std::vector<J> tracks(const J& i, const S& kind) {
    std::vector<J> r;
    for (auto& s : i.value("streams", J::array()))
        if (s.value("codec_type", S{}) == kind)
            r.push_back(s);
    return r;
}
J video(const J& i) {
    auto v = tracks(i, "video");
    if (v.empty())
        throw Error("No video stream");
    return v.front();
}
double num(const J& j, const S& k, double fallback = 0) {
    try {
        auto x = j.at(k);
        return x.is_number() ? x.get<double>() : std::stod(x.get<S>());
    } catch (...) {
        return fallback;
    }
}
double ratio(S s, double fallback = 1) {
    try {
        auto p = s.find_first_of(":/");
        double a = std::stod(s.substr(0, p)), b = p == S::npos ? 1 : std::stod(s.substr(p + 1));
        return a > 0 && b > 0 && std::isfinite(a / b) ? a / b : fallback;
    } catch (...) {
        return fallback;
    }
}
double sar(const J& v) { return ratio(v.value("sample_aspect_ratio", S{"1:1"})); }
double fps(const J& v) {
    auto r = ratio(v.value("avg_frame_rate", S{"0/0"}), 0);
    return r > 0 ? r : ratio(v.value("r_frame_rate", S{"30/1"}), 30);
}
int even(double x) { return std::max(2, 2 * static_cast<int>(std::round(x / 2))); }
using Dim = std::pair<int, int>;
Dim square(const J& v) {
    int w = v.at("width"), h = v.at("height");
    auto r = sar(v);
    return r >= 1 ? Dim{even(w * r), even(h)} : Dim{even(w), even(h / r)};
}
Dim bounds(S s) {
    s = lower(s);
    if (s == "1080p")
        return {1920, 1080};
    if (s == "1440p")
        return {2560, 1440};
    if (s == "4k")
        return {3840, 2160};
    if (s == "8k" || s == "max")
        return {7680, 4320};
    std::smatch m;
    if (!std::regex_match(s, m, std::regex("([0-9]{1,4})x([0-9]{1,4})")))
        throw Error("Choose 1080p, 1440p, 4k, 8k or WIDTHxHEIGHT");
    int w = std::stoi(m[1]), h = std::stoi(m[2]);
    if (w < 2 || h < 2 || w % 2 || h % 2 || std::max(w, h) > 7680 || 1LL * w * h > 7680LL * 4320)
        throw Error("Invalid dimensions");
    return {w, h};
}
Dim target(const J& v, Dim b) {
    auto [w, h] = b;
    double r = double(v.at("width").get<int>()) / v.at("height").get<int>() * sar(v);
    return r >= double(w) / h ? Dim{w, std::min(h, even(w / r))} : Dim{std::min(w, even(h * r)), h};
}
S dims(Dim d) { return std::to_string(d.first) + "x" + std::to_string(d.second); }
fs::path child(const fs::path& p, const S& name) {
    for (auto& e : fs::directory_iterator(p))
        if (lower(e.path().filename().string()) == lower(name))
            return e.path();
    return {};
}
struct Source {
    fs::path path, ifo;
    bool dvd;
    S name;
};
Source source(const fs::path& p) {
    if (!fs::exists(p))
        throw Error("Input not found: " + p.string());
    if (fs::is_directory(p)) {
        auto nested = child(p, "VIDEO_TS"),
             folder = !nested.empty() && fs::is_directory(nested) ? nested : p;
        auto ifo = child(folder, "VIDEO_TS.IFO");
        if (ifo.empty() || !fs::is_regular_file(ifo))
            throw Error("Folder lacks VIDEO_TS.IFO");
        bool vob = false;
        for (auto& e : fs::directory_iterator(folder))
            if (lower(e.path().extension().string()) == ".vob")
                vob = true;
        if (!vob)
            throw Error("DVD folder contains no VOBs");
        return {
            p, ifo, true,
            (lower(p.filename().string()) == "video_ts" ? p.parent_path() : p).filename().string()};
    }
    if (lower(p.filename().string()) == "video_ts.ifo")
        return source(p.parent_path());
    return {p,
            {},
            lower(p.extension().string()) == ".iso" || p.string().starts_with("/dev/"),
            p.stem().string()};
}
int ifo_count(const fs::path& p) {
    if (p.empty())
        return 0;
    std::ifstream f(p, std::ios::binary);
    std::array<unsigned char, 2048> b{};
    if (!f.read(reinterpret_cast<char*>(b.data()), b.size()) ||
        std::memcmp(b.data(), "DVDVIDEO-VMG", 12))
        return 0;
    unsigned sector = 0;
    for (int i = 0xc4; i < 0xc8; ++i)
        sector = (sector << 8) | b[i];
    if (!sector)
        return 0;
    f.seekg(static_cast<std::streamoff>(sector) * 2048);
    unsigned char c[2]{};
    if (!f.read(reinterpret_cast<char*>(c), 2))
        return 0;
    int n = c[0] * 256 + c[1];
    return n >= 1 && n <= 99 ? n : 0;
}
V dvdopts(int title, bool pre) {
    return {"-f", "dvdvideo", "-title", std::to_string(title), "-preindex", pre ? "1" : "0"};
}
void require_dvd() {
    if (run({"ffmpeg", "-hide_banner", "-demuxers"}, true).find("dvdvideo") == S::npos)
        throw Error("FFmpeg needs dvdvideo (libdvdnav/libdvdread). See installation instructions.");
}
struct Title {
    int number;
    double seconds;
};
std::vector<Title> titles(const Source& s) {
    std::vector<Title> out;
    if (has("lsdvd"))
        try {
            auto xml = run({"lsdvd", "-Ox", s.path.string()}, true);
            std::regex track(R"(<track>([\s\S]*?)</track>)"), ix(R"(<ix>\s*([0-9]+)\s*</ix>)"),
                len(R"(<length>\s*([0-9.]+)\s*</length>)");
            for (auto i = std::sregex_iterator(xml.begin(), xml.end(), track);
                 i != std::sregex_iterator(); ++i) {
                S t = (*i)[1];
                std::smatch a, b;
                if (std::regex_search(t, a, ix) && std::regex_search(t, b, len))
                    out.push_back({std::stoi(a[1]), std::stod(b[1])});
            }
        } catch (const std::exception&) {
            if (interrupted)
                throw;
        }
    if (out.empty()) {
        int n = ifo_count(s.ifo);
        if (n == 1)
            return {{1, 0}};
        if (n > 1)
            say("Scanning " + std::to_string(n) + " DVD titles...");
        for (int i = 1; i <= n; ++i)
            try {
                auto a = dvdopts(i, false);
                a.push_back(s.path.string());
                auto j = probe(a);
                video(j);
                out.push_back({i, num(j.value("format", J::object()), "duration")});
            } catch (const std::exception&) {
                if (interrupted)
                    throw;
            }
    }
    std::stable_sort(out.begin(), out.end(), [](auto a, auto b) { return a.seconds > b.seconds; });
    return out;
}
S ask(const S& q) {
    std::cerr << q;
    S s;
    if (!std::getline(std::cin, s))
        throw Error("Input closed");
    return trim(s);
}
using Menu = std::vector<std::pair<S, S>>;
S choose(const S& q, const Menu& m, size_t def = 0) {
    for (size_t i = 0; i < m.size(); ++i)
        say("  " + std::to_string(i + 1) + ". " + m[i].second + (i == def ? " (default)" : ""));
    for (;;) {
        auto s = ask(q + " [" + std::to_string(def + 1) + "]: ");
        if (s.empty())
            return m.at(def).first;
        try {
            size_t used = 0;
            auto n = std::stoul(s, &used);
            if (used == s.size() && n && n <= m.size())
                return m[n - 1].first;
        } catch (...) {
        }
        say("Enter a number from the menu.");
    }
}
bool yes(const S& q, bool def = true) {
    for (;;) {
        auto s = lower(ask(q + (def ? " [Y/n]: " : " [y/N]: ")));
        if (s.empty())
            return def;
        if (s == "y" || s == "yes")
            return true;
        if (s == "n" || s == "no")
            return false;
    }
}
Menu engines() {
    Menu m;
#if defined(__APPLE__) && defined(__aarch64__)
    if (has(engine())) {
        m.push_back({"apple", "Apple VideoToolbox AI (10-bit)"});
        m.push_back({"metalfx", "MetalFX Spatial (fast)"});
    }
#endif
    m.push_back({"lanczos", "Lanczos (non-AI fallback)"});
    return m;
}
struct Options {
    S input, output, size, engine, mode, work;
    int title = 0;
    double preview = 0, bitrate = 0;
    bool denoise = false, overwrite = false, download = false, noninteractive = false;
};
double positive(const S& s) {
    size_t n;
    double v = std::stod(s, &n);
    if (n != s.size() || !std::isfinite(v) || v <= 0 || v >= 1e8)
        throw Error("Expected positive number: " + s);
    return v;
}
int title_number(const S& s) {
    double d = positive(s);
    if (d > 99 || std::floor(d) != d)
        throw Error("DVD title must be an integer 1–99");
    return int(d);
}
S filters(const J& v, const Options& a) {
    auto trc = v.value("color_transfer", S{});
    if (trc == "smpte2084" || trc == "arib-std-b67")
        throw Error("HDR input not supported");
    V f;
    if (a.mode == "auto")
        f.push_back("bwdif=mode=send_frame:parity=auto:deint=interlaced");
    else if (a.mode == "bob")
        f.push_back("bwdif=mode=send_field:parity=auto:deint=all");
    else if (a.mode == "film")
        add(f, {"fieldmatch", "yadif=deint=interlaced", "decimate"});
    if (a.denoise)
        f.push_back("hqdn3d=1.2:1.0:2.0:1.5");
    auto [w, h] = square(v);
    auto cs = v.value("color_space", S{});
    if (cs != "bt709" && cs != "bt470bg" && cs != "smpte170m" && cs != "smpte240m" &&
        cs != "bt2020nc")
        cs = v.at("height") == 576              ? "bt470bg"
             : v.at("height").get<int>() <= 480 ? "smpte170m"
                                                : "bt709";
    auto prim = v.value("color_primaries", S{});
    if (prim != "bt709" && prim != "bt470bg" && prim != "smpte170m" && prim != "smpte240m" &&
        prim != "bt2020")
        prim = cs == "bt2020nc" ? "bt2020" : cs;
    if (trc != "bt709" && trc != "gamma28" && trc != "gamma22" && trc != "smpte170m" &&
        trc != "smpte240m" && trc != "bt2020-10" && trc != "bt2020-12")
        trc = "bt709";
    S rng = v.value("color_range", S{}) == "pc" ? "pc" : "tv";
    add(f, {"scale=" + std::to_string(w) + ":" + std::to_string(h) + ":flags=lanczos", "setsar=1",
            "colorspace=ispace=" + cs + ":iprimaries=" + prim + ":itrc=" + trc + ":irange=" + rng +
                ":all=bt709:range=tv:format=yuv422p10"});
    S r;
    for (auto& s : f) {
        if (!r.empty())
            r += ",";
        r += s;
    }
    return r;
}
struct Temp {
    fs::path p;
    explicit Temp(const fs::path& dir) {
        fs::create_directories(dir);
        auto s = (dir / ".dvdmax-XXXXXX").string();
        if (!mkdtemp(s.data()))
            throw Error("Cannot create scratch directory");
        p = s;
    }
    ~Temp() {
        std::error_code ec;
        fs::remove_all(p, ec);
    }
    Temp(const Temp&) = delete;
};
double start(const J& j) { return num(j, "start_time"); }
double duration(const J& i) {
    auto v = video(i);
    double d = num(v, "duration", -1);
    if (d >= 0)
        return d;
    S s = v.value("tags", J::object()).value("DURATION", S{});
    int h, m;
    double sec;
    char c1, c2;
    std::istringstream ss(s);
    if (ss >> h >> c1 >> m >> c2 >> sec && c1 == ':' && c2 == ':')
        return h * 3600 + m * 60 + sec - start(v);
    throw Error("Missing video duration for verification");
}
void verify(const fs::path& out, const fs::path& normal, const fs::path& original, Dim size,
            double preview) {
    auto a = probe(out), b = probe(normal), c = probe(original);
    auto v = video(a);
    if (Dim{v.at("width"), v.at("height")} != size || std::abs(sar(v) - 1) > 1e-6)
        throw Error("Output dimensions or aspect mismatch");
    if (v.value("codec_name", S{}) != "hevc")
        throw Error("Expected HEVC video");
    if (std::abs(duration(a) - duration(b)) > std::max(.5, 3 / fps(video(b))))
        throw Error("Video duration mismatch");
    for (S kind : {"audio", "subtitle"}) {
        auto x = tracks(c, kind), y = tracks(a, kind);
        if (x.size() != y.size())
            throw Error(kind + " stream count mismatch");
        for (size_t n = 0; n < x.size(); ++n) {
            if (x[n].value("codec_name", S{}) != y[n].value("codec_name", S{}))
                throw Error(kind + " codec mismatch");
            if (kind == "audio" &&
                std::abs((start(x[n]) - start(video(c))) - (start(y[n]) - start(v))) > .12)
                throw Error("Audio/video start offset mismatch");
        }
    }
    if (a.value("chapters", J::array()).size() != c.value("chapters", J::array()).size())
        throw Error("Chapter count mismatch");
    if (preview && duration(a) > preview + 1)
        throw Error("Preview exceeds requested duration");
    say("Verified HEVC, resolution, duration, tracks, audio offsets and chapter count.");
}
void convert(const Options& a, const Source& s, const fs::path& out) {
    if (s.dvd)
        require_dvd();
    auto m = engines();
    if (std::none_of(m.begin(), m.end(), [&](auto& x) { return x.first == a.engine; }))
        throw Error("Requested engine unavailable; install native engine or select Lanczos");
    if (lower(out.extension().string()) != ".mkv" || out == s.path)
        throw Error("Output must be a different MKV path");
    if (fs::exists(out) && !a.overwrite)
        throw Error("Output exists");
    fs::create_directories(out.parent_path());
    Temp t(a.work.empty() ? out.parent_path() : expand(a.work)), dest(out.parent_path());
    auto original = t.p / "source.mkv", normal = t.p / "normal.mov", scaled = t.p / "scaled.mp4",
         partial = dest.p / "result.mkv";
    V in = s.dvd ? dvdopts(a.title, !a.preview) : V{};
    add(in, {"-i", s.path.string()});
    if (a.preview)
        add(in, {"-t", std::to_string(a.preview)});
    say("[1/5] Extracting DVD title and tracks");
    add(in, {"-map", "0:v:0", "-map", "0:a?", "-map", "0:s?", "-map_chapters", "0", "-c", "copy",
             "-avoid_negative_ts", "make_zero", original.string()});
    ff(in);
    auto info = probe(original), v = video(info);
    auto size = target(v, bounds(a.size)), srcsize = square(v);
    if (size.first < srcsize.first || size.second < srcsize.second)
        throw Error("Target is smaller than source");
    say("[2/5] Restoring video, aspect ratio and color");
    ff({"-i",
        original.string(),
        "-map",
        "0:v:0",
        "-an",
        "-sn",
        "-vf",
        filters(v, a),
        "-fps_mode",
        "passthrough",
        "-c:v",
        "prores_ks",
        "-profile:v",
        "3",
        "-pix_fmt",
        "yuv422p10le",
        "-color_primaries",
        "bt709",
        "-color_trc",
        "bt709",
        "-colorspace",
        "bt709",
        "-color_range",
        "tv",
        normal.string()});
    auto norm = probe(normal);
    size = target(video(norm), bounds(a.size));
    double bitrate = a.bitrate ? a.bitrate
                               : std::max(8., std::round(double(size.first) * size.second *
                                                         fps(video(norm)) * .16 / 1e6));
    say("[3/5] " + a.engine + " upscaling to " + dims(size));
    if (a.engine == "lanczos") {
        V cmd = {"-i",
                 normal.string(),
                 "-an",
                 "-vf",
                 "scale=" + std::to_string(size.first) + ":" + std::to_string(size.second) +
                     ":flags=lanczos,setsar=1",
                 "-fps_mode",
                 "passthrough"};
#ifdef __APPLE__
        add(cmd, {"-c:v", "hevc_videotoolbox", "-allow_sw", "0", "-pix_fmt", "p010le"});
#else
        add(cmd, {"-c:v", "libx265", "-preset", "fast", "-pix_fmt", "yuv420p10le"});
#endif
        add(cmd, {"-b:v", std::to_string(bitrate) + "M", "-tag:v", "hvc1", "-color_primaries",
                  "bt709", "-color_trc", "bt709", "-colorspace", "bt709", scaled.string()});
        ff(cmd);
    } else {
        V cmd = {engine(),
                 normal.string(),
                 scaled.string(),
                 "--engine",
                 a.engine == "apple" ? "ml" : "metalfx",
                 "--size",
                 dims(size),
                 "--bitrate",
                 std::to_string(bitrate)};
        if (a.engine == "apple" && a.download)
            cmd.push_back("--download-model");
        run(cmd);
    }
    say("[4/5] Remuxing original audio, subtitles and chapters");
    ff({"-itsoffset",
        std::to_string(start(v) - start(info.value("format", J::object()))),
        "-i",
        scaled.string(),
        "-i",
        original.string(),
        "-map",
        "0:v:0",
        "-map",
        "1:a?",
        "-map",
        "1:s?",
        "-map_chapters",
        "1",
        "-map_metadata",
        "1",
        "-c",
        "copy",
        "-avoid_negative_ts",
        "make_zero",
        partial.string()});
    say("[5/5] Validating output");
    verify(partial, normal, original, size, a.preview);
    if (a.overwrite)
        fs::rename(partial, out);
    else
        fs::create_hard_link(partial, out);
    say("Saved: " + out.string());
}
void wizard(Options a, const Source& s) {
    say("DVDMax " + S(version) + " | " + s.name);
    if (s.dvd) {
        require_dvd();
        if (!a.title) {
            auto ts = titles(s);
            Menu m;
            for (auto& t : ts) {
                int d = static_cast<int>(t.seconds);
                m.push_back(
                    {std::to_string(t.number), "Title " + std::to_string(t.number) +
                                                   (d > 0 ? " · " + std::to_string(d / 60) + "m " +
                                                                std::to_string(d % 60) + "s"
                                                          : "")});
            }
            if (m.empty()) {
                auto t = ask("Title metadata unavailable. DVD title [1]: ");
                a.title = t.empty() ? 1 : title_number(t);
            } else if (m.size() == 1) {
                a.title = std::stoi(m[0].first);
                say("Selected " + m[0].second);
            } else
                a.title = std::stoi(choose("DVD title", m));
        }
    }
    if (!a.title)
        a.title = 1;
    if (a.size.empty())
        a.size = choose("Resolution",
                        {{"1080p", "1080p"},
                         {"1440p", "1440p"},
                         {"4k", "4K UHD (recommended)"},
                         {"8k", "8K UHD (maximum)"}},
                        2);
    if (a.engine.empty())
        a.engine = choose("Upscaling engine", engines());
    if (a.engine == "apple" && !a.download)
        a.download = yes("Allow macOS to download Apple's AI model if needed?");
    if (a.mode.empty())
        a.mode = "auto";
    say("Automatic aspect ratio, SDR color correction and flagged-frame deinterlacing.");
    if (yes("Change advanced restoration settings?", false)) {
        a.mode = choose("Deinterlacing", {{"auto", "Automatic"},
                                          {"bob", "Double-rate interlaced TV"},
                                          {"film", "Inverse telecine (film only)"},
                                          {"off", "Off"}});
        a.denoise = yes("Apply mild noise reduction?", a.denoise);
    }
    auto path =
        fs::path(env("HOME")) / "Movies" / "DVDMax" /
        (s.name + (s.dvd ? " - Title " + std::to_string(a.title) : "") + " - " + a.size + ".mkv");
    auto input = ask("Output file [" + path.string() + "]: ");
    if (!input.empty())
        path = expand(input);
    if (fs::exists(path) && !a.overwrite) {
        if (!yes("Replace existing output?", false))
            return;
        a.overwrite = true;
    }
    auto action =
        a.preview ? S("preview")
                  : choose("Action",
                           {{"preview", "Preview first 10 seconds, then approve full conversion"},
                            {"full", "Convert full title"},
                            {"exit", "Cancel"}});
    if (action == "exit")
        return;
    if (action == "preview") {
        if (!a.preview)
            a.preview = 10;
        auto prev = path.parent_path() / (path.stem().string() + " - Preview.mkv");
        if (fs::exists(prev))
            prev = path.parent_path() /
                   (path.stem().string() + " - Preview " + std::to_string(getpid()) + ".mkv");
        auto p = a;
        p.overwrite = false;
        convert(p, s, prev);
#ifdef __APPLE__
        if (yes("Open preview?"))
            try {
                run({"open", prev.string()});
            } catch (const Error& e) {
                say(e.what());
            }
#endif
        if (!yes("Convert entire title with these settings?", false))
            return;
        a.preview = 0;
    }
    convert(a, s, path);
}
void doctor() {
    for (auto x : V{"ffmpeg", "ffprobe", "lsdvd", engine()})
        say(x + ": " + (has(x) ? "available" : "not installed"));
    if (!has("ffmpeg") || !has("ffprobe"))
        throw Error("Install FFmpeg");
    require_dvd();
    say("DVD navigation available. Native ML/8K requires an actual preview.");
}
void help() {
    std::cout << "DVDMax " << version
              << "\nUsage: dvdmax INPUT [OUTPUT] [options]\n       dvdmax doctor\n       dvdmax "
                 "convert INPUT OUTPUT [options]\nOptions: --title N --size "
                 "1080p|1440p|4k|8k|WIDTHxHEIGHT\n  --engine apple|metalfx|lanczos --preview "
                 "SECONDS --bitrate MBPS\n  --deinterlace auto|bob|film|off --denoise "
                 "--no-denoise\n  --download-model --work-dir DIR --overwrite --non-interactive\n";
}
#ifndef DVDMAX_TEST
int main(int argc, char** argv) {
    signal(SIGINT, interrupt);
    signal(SIGTERM, interrupt);
    try {
        auto config = fs::path(env("HOME")) / ".local/share/dvdmax/ffmpeg-bin";
        std::ifstream f(config);
        S prefix;
        if (std::getline(f, prefix) && !prefix.empty() && has(prefix + "/ffmpeg"))
            setenv("PATH", (prefix + ":" + env("PATH")).c_str(), 1);
        if (argc == 1) {
            help();
            return 0;
        }
        Options a;
        V pos;
        for (int i = 1; i < argc; ++i) {
            S x = argv[i];
            auto val = [&]() {
                if (++i >= argc)
                    throw Error("Missing value for " + x);
                return S(argv[i]);
            };
            if (x == "--help" || x == "-h") {
                help();
                return 0;
            } else if (x == "--version") {
                std::cout << version << '\n';
                return 0;
            } else if (x == "doctor" && argc == 2) {
                doctor();
                return 0;
            } else if (x == "convert" && i == 1)
                a.noninteractive = true;
            else if (x == "--size")
                a.size = val();
            else if (x == "--title")
                a.title = title_number(val());
            else if (x == "--engine")
                a.engine = val();
            else if (x == "--deinterlace")
                a.mode = val();
            else if (x == "--preview")
                a.preview = positive(val());
            else if (x == "--bitrate")
                a.bitrate = positive(val());
            else if (x == "--work-dir")
                a.work = val();
            else if (x == "--denoise")
                a.denoise = true;
            else if (x == "--no-denoise")
                a.denoise = false;
            else if (x == "--download-model")
                a.download = true;
            else if (x == "--overwrite")
                a.overwrite = true;
            else if (x == "--non-interactive")
                a.noninteractive = true;
            else if (x.starts_with("-"))
                throw Error("Unknown option " + x);
            else
                pos.push_back(x);
        }
        if (pos.empty() || pos.size() > 2)
            throw Error("Specify input and optional output");
        if (!a.size.empty())
            bounds(a.size);
        if (!a.mode.empty() && a.mode != "auto" && a.mode != "bob" && a.mode != "film" &&
            a.mode != "off")
            throw Error("Invalid deinterlace mode");
        if (!a.engine.empty() && a.engine != "apple" && a.engine != "metalfx" &&
            a.engine != "lanczos")
            throw Error("Invalid engine");
        if (!has("ffmpeg") || !has("ffprobe"))
            throw Error("FFmpeg and FFprobe required");
        auto s = source(expand(pos[0]));
        if (pos.size() == 1 && !a.noninteractive)
            wizard(a, s);
        else {
            if (pos.size() != 2)
                throw Error("Output required in noninteractive mode");
            if (!a.title)
                a.title = 1;
            if (a.size.empty())
                a.size = "max";
            if (a.engine.empty())
                a.engine = "apple";
            if (a.mode.empty())
                a.mode = "auto";
            convert(a, s, expand(pos[1]));
        }
        return 0;
    } catch (const std::exception& e) {
        say("dvdmax: " + S(e.what()));
        return interrupted ? 130 : 1;
    }
}
#endif
