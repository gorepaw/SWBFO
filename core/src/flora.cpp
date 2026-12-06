#include "swbfo/core/flora.h"

#include <algorithm>
#include <cstring>
#include <fstream>
#include <iterator>
#include <stdexcept>

namespace swbfo::core {

namespace {

constexpr char magic[4] = {'S', 'W', 'T', 'R'};
constexpr uint32_t version = 1;

template <class T>
void put(std::string& out, T value) {
    char bytes[sizeof(T)];
    std::memcpy(bytes, &value, sizeof(T));
    out.append(bytes, sizeof(T));
}

class Reader {
public:
    explicit Reader(const std::string& data) : data_(data) {}
    template <class T>
    T get() {
        if (pos_ + sizeof(T) > data_.size()) throw std::runtime_error("flora trunks: truncated");
        T value;
        std::memcpy(&value, data_.data() + pos_, sizeof(T));
        pos_ += sizeof(T);
        return value;
    }
    std::string bytes(size_t n) {
        if (pos_ + n > data_.size()) throw std::runtime_error("flora trunks: truncated");
        std::string s = data_.substr(pos_, n);
        pos_ += n;
        return s;
    }

private:
    const std::string& data_;
    size_t pos_ = 0;
};

} // namespace

std::filesystem::path flora_trunks_path(const std::filesystem::path& bake) {
    return std::filesystem::path(bake.string() + ".trees");
}

void save_flora_trunks(const std::filesystem::path& path, const FloraTrunks& trunks) {
    if (trunks.offsets.size() != size_t(trunks.cells_w) * size_t(trunks.cells_h) + 1 ||
        trunks.offsets.back() != trunks.instances.size() || trunks.models.size() > 256) {
        throw std::runtime_error("flora trunks: inconsistent");
    }
    std::string out(magic, 4);
    put(out, version);
    put(out, float(trunks.cell));
    put(out, int32_t(trunks.cell_x0));
    put(out, int32_t(trunks.cell_z0));
    put(out, int32_t(trunks.cells_w));
    put(out, int32_t(trunks.cells_h));
    put(out, uint32_t(trunks.models.size()));
    for (const FloraTrunks::Model& m : trunks.models) {
        const size_t n = std::min<size_t>(m.name.size(), 255);
        put(out, uint8_t(n));
        out.append(m.name, 0, n);
        put(out, m.radius);
        put(out, m.height);
    }
    for (const uint32_t o : trunks.offsets) put(out, o);
    for (const FloraTrunks::Instance& in : trunks.instances) {
        put(out, in.x);
        put(out, in.z);
        put(out, in.model);
        put(out, in.scale);
    }
    std::ofstream file(path, std::ios::binary);
    if (!file || !file.write(out.data(), std::streamsize(out.size()))) {
        throw std::runtime_error("cannot write " + path.string());
    }
}

FloraTrunks load_flora_trunks(const std::filesystem::path& path) {
    std::ifstream file(path, std::ios::binary);
    if (!file) throw std::runtime_error("cannot read " + path.string());
    const std::string data((std::istreambuf_iterator<char>(file)), {});
    Reader in(data);
    if (in.bytes(4) != std::string(magic, 4)) throw std::runtime_error(path.string() + ": not flora trunks");
    if (in.get<uint32_t>() != version) throw std::runtime_error(path.string() + ": another version");
    FloraTrunks t;
    t.cell = in.get<float>();
    t.cell_x0 = in.get<int32_t>();
    t.cell_z0 = in.get<int32_t>();
    t.cells_w = in.get<int32_t>();
    t.cells_h = in.get<int32_t>();
    if (t.cell <= 0 || t.cells_w < 0 || t.cells_h < 0 || size_t(t.cells_w) * size_t(t.cells_h) > (1u << 24)) {
        throw std::runtime_error(path.string() + ": bad grid");
    }
    const uint32_t models = in.get<uint32_t>();
    if (models > 256) throw std::runtime_error(path.string() + ": too many models");
    for (uint32_t i = 0; i < models; ++i) {
        FloraTrunks::Model m;
        m.name = in.bytes(in.get<uint8_t>());
        m.radius = in.get<float>();
        m.height = in.get<float>();
        t.models.push_back(std::move(m));
    }
    t.offsets.resize(size_t(t.cells_w) * size_t(t.cells_h) + 1);
    for (uint32_t& o : t.offsets) o = in.get<uint32_t>();
    const size_t count = t.offsets.back();
    for (size_t c = 0; c + 1 < t.offsets.size(); ++c) {
        if (t.offsets[c] > t.offsets[c + 1]) throw std::runtime_error(path.string() + ": bad offsets");
    }
    t.instances.resize(count);
    for (FloraTrunks::Instance& i : t.instances) {
        i.x = in.get<uint16_t>();
        i.z = in.get<uint16_t>();
        i.model = in.get<uint8_t>();
        i.scale = in.get<uint8_t>();
        if (i.model >= t.models.size()) throw std::runtime_error(path.string() + ": bad model");
    }
    return t;
}

} // namespace swbfo::core
