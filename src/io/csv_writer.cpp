#include "io/csv_writer.hpp"

#include <locale>

#include "core/error.hpp"

namespace eh {

CsvSnapshotWriter::CsvSnapshotWriter(const std::filesystem::path& path)
    : out_(path, std::ios::out | std::ios::trunc), path_(path) {
    if (!out_) throw IoError("cannot open for writing: " + path.string());
    out_.imbue(std::locale::classic());
    out_.precision(17);
    out_ << "step,time,id,mass,x,y,z,vx,vy,vz,kind\n";
}

void CsvSnapshotWriter::write(const SnapshotFrame& frame) {
    const Bodies& b = frame.bodies;
    for (std::size_t i = 0; i < b.size(); ++i) {
        out_ << frame.step << ',' << frame.time << ',' << b.id(i) << ',' << b.mass(i) << ','
             << b.px()[i] << ',' << b.py()[i] << ',' << b.pz()[i] << ',' << b.vx()[i] << ','
             << b.vy()[i] << ',' << b.vz()[i] << ',' << static_cast<int>(b.kinds()[i]) << '\n';
    }
    if (!out_) throw IoError("write failed: " + path_.string());
}

void CsvSnapshotWriter::flush() {
    out_.flush();
    if (!out_) throw IoError("flush failed: " + path_.string());
}

}  // namespace eh
