#define DVDMAX_TEST
#include "../src/main.cpp"
#include <cassert>
int main() {
    J ntsc = {{"width", 720}, {"height", 480}, {"sample_aspect_ratio", "32:27"}};
    J four = {{"width", 720}, {"height", 480}, {"sample_aspect_ratio", "8:9"}};
    J pal = {{"width", 720}, {"height", 576}, {"sample_aspect_ratio", "64:45"}};
    assert((target(ntsc, bounds("8k")) == Dim{7680, 4320}));
    assert((target(four, bounds("4k")) == Dim{2880, 2160}));
    assert((square(pal) == Dim{1024, 576}));
    for (auto s : {"9k", "3841x2160", "99999x10000", "0x0"}) {
        bool fail = false;
        try {
            bounds(s);
        } catch (const Error&) {
            fail = true;
        }
        assert(fail);
    }
    Temp t(fs::temp_directory_path());
    auto root = t.p / "DVD", folder = root / "VIDEO_TS";
    fs::create_directories(folder);
    auto ifo = folder / "VIDEO_TS.IFO";
    std::array<unsigned char, 4096> b{};
    memcpy(b.data(), "DVDVIDEO-VMG", 12);
    b[0xc7] = 1;
    b[2049] = 4;
    std::ofstream f(ifo, std::ios::binary);
    f.write(reinterpret_cast<char*>(b.data()), b.size());
    f.close();
    std::ofstream(folder / "VTS_01_1.VOB").close();
    for (auto p : {root, folder, ifo}) {
        auto s = source(p);
        assert(s.dvd && s.ifo == ifo && s.name == "DVD");
    }
    assert(ifo_count(ifo) == 4);
    auto iso = t.p / "disc.iso", vob = t.p / "clip.vob";
    std::ofstream(iso).close();
    std::ofstream(vob).close();
    assert(source(iso).dvd && !source(vob).dvd);
    bool fail = false;
    try {
        source(t.p);
    } catch (const Error&) {
        fail = true;
    }
    assert(fail);
    Options a;
    a.mode = "auto";
    assert(filters(four, a).find("deint=interlaced") != S::npos);
    a.mode = "film";
    a.denoise = true;
    assert(filters(four, a).find("decimate") != S::npos &&
           filters(four, a).find("hqdn3d") != S::npos);
    assert((dvdopts(3, true) == V{"-f", "dvdvideo", "-title", "3", "-preindex", "1"}));
    assert(run({"printf", "%s", "spaces ; $()"}, true) == "spaces ; $()");
    fail = false;
    try {
        run({"false"}, true);
    } catch (const Error&) {
        fail = true;
    }
    assert(fail);
    std::cout << "C++ unit tests passed\n";
}
